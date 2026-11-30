"""Battle decisions for autoplay: whose turn, heal or attack.

The battle works on playerData (ov01: one CalcUnitParam per party member, 0x180 bytes, the
SaveData record layout): max HP/EP at +0x00, current HP/EP at +0x34, the character id at
+0x38.  pManUnit is the unit the player commands (its work +0x84 is its playerData entry).

A turn: when someone is below HEAL_AT of their HP and the acting member has Medica (Shion,
2 EP), cast it on the lowest (CROSS menu -> Ether -> Medica -> target: the default is the
caster, RIGHT steps to the next member); otherwise attack (TRIANGLE: the far attack, which
also reaches flying enemies; SQUARE the near one, CIRCLE the finisher).
"""
import struct

UP_SIZE = 0x180
SHION = 3
HEAL_AT = 0.5
LOG = "/srv/projects/xsg-i-decomp/.work/agent/battle.log"
_last = None


def members(ctl):
    pd = ctl(op="sym", name="playerData")["addr"]
    out = []
    for i in range(4):
        b = bytes.fromhex(ctl(op="peek", addr=pd + i * UP_SIZE, n=0x44)["hex"])
        mhp, mep = struct.unpack_from("<hh", b, 0)
        if mhp <= 0:
            break
        hp, ep, chara = struct.unpack_from("<hhh", b, 0x34)
        wait = struct.unpack_from("<h", b, 0x40)[0]
        out.append({"slot": i, "chara": chara, "hp": hp, "max_hp": mhp, "ep": ep, "max_ep": mep, "wait": wait})
    return out


def acting(ctl, ms):
    """The member the player commands now: pManUnit (ov01, next to pActUnit) -> work -> up."""
    u32 = lambda a: struct.unpack("<I", bytes.fromhex(ctl(op="peek", addr=a, n=4)["hex"]))[0]
    t = u32(ctl(op="sym", name="pManUnit")["addr"])
    if not t:
        return None
    up = u32(u32(t + 0x10) + 0x84)
    pd = ctl(op="sym", name="playerData")["addr"]
    slot, r = divmod(up - pd, UP_SIZE)
    if r or not 0 <= slot < len(ms):
        return None
    return ms[slot]


def menu_open(ctl):
    """menuOpenChkBat: pMenuBat is set while the battle menu is open."""
    a = ctl(op="sym", name="pMenuBat")["addr"]
    return struct.unpack("<I", bytes.fromhex(ctl(op="peek", addr=a, n=4)["hex"]))[0] != 0


def heal(ctl, caster, target, ms):
    """Medica from the caster on target (slots: the targeting cursor starts on the caster)."""
    ctl(op="press", buttons="CROSS", hold=2, gap=20)    # menu (Ether is the first entry)
    ctl(op="press", buttons="CIRCLE", hold=2, gap=20)   # Ether list (Medica first)
    ctl(op="press", buttons="CIRCLE", hold=2, gap=20)   # Medica -> targets
    alive = [m for m in ms if m["hp"] > 0]
    steps = (alive.index(target) - alive.index(caster)) % len(alive)
    for _ in range(steps):
        ctl(op="press", buttons="RIGHT", hold=2, gap=10)
    ctl(op="press", buttons="CIRCLE", hold=2, gap=30)


def turn(ctl, tick):
    """One input for the battle; returns a short description of what was done."""
    global _last
    ms = members(ctl)
    if menu_open(ctl):   # the battle menu (Ether/Item...) left open: back out of it
        ctl(op="press", buttons="CROSS", hold=2, gap=12)
        return "close menu"
    me = acting(ctl, ms)
    if me is None:
        _last = None
        ctl(op="press", buttons="CIRCLE", hold=2, gap=8)   # messages; nobody of ours to command
        return "wait"
    if me["slot"] != _last:
        _last = me["slot"]
        with open(LOG, "a") as f:
            f.write(f"turn {me['chara']}: " + " ".join(f"{m['chara']}:{m['hp']}/{m['max_hp']} ep{m['ep']}" for m in ms) + "\n")
    low = min(ms, key=lambda m: m["hp"] / max(1, m["max_hp"]))
    if (me["chara"] == SHION and me["ep"] >= 2 and low["hp"] > 0
            and low["hp"] < HEAL_AT * low["max_hp"]):
        heal(ctl, me, low, ms)
        ctl(op="idle", n=90)   # the cast: pManUnit still names the caster meanwhile
        return f"heal {low['chara']}"
    # a combo: far, near, then the finisher (CIRCLE, offered once the AP allow it); the game
    # ignores a button its menu does not offer.  (CROSS would open the battle menu at the
    # start of a turn, and "End" the turn mid-combo: not needed, the AP run out.)
    ctl(op="press", buttons=("TRIANGLE", "SQUARE", "CIRCLE")[tick % 3], hold=2, gap=12)
    return "attack"
