"""Battle decisions for autoplay: whose turn, heal or attack.

The battle works on playerData (ov01: one CalcUnitParam per party member, 0x180 bytes, the
SaveData record layout): max HP/EP at +0x00, current HP/EP at +0x34, the character id at
+0x38.  pManUnit is the unit the player commands (its work +0x84 is its playerData entry).

A turn: when someone is below HEAL_AT of their HP and the acting member has Medica (Shion,
2 EP), cast it on the lowest (CROSS menu -> Ether -> Medica -> target: the default is the
caster, RIGHT steps to the next member); otherwise attack (TRIANGLE: the far attack, which
also reaches flying enemies; SQUARE the near one, CIRCLE the finisher).

Where it can, it lets the party fight by itself with the game's auto battle instead ([game] auto_battle, L3; the
HUD's battle.auto_can / auto_on): that heals with Ether or Med Kits, uses Boost and picks the blows by the game's own
formulas (port/runtime/auto_fight.c).  Any other button switches it off, so nothing else is pressed while it plays.
"""
import os
import struct

UP_SIZE = 0x180
SHION = 3
HEAL_AT = 0.4
_healed = set()   # members who healed since the enemy last hit (one healer at a time)
LOG = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))), ".work", "agent", "battle.log")   # this checkout's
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


def _u32(ctl, name):
    return struct.unpack("<I", bytes.fromhex(ctl(op="peek", addr=name, n=4)["hex"]))[0]


def _open_menu(ctl):
    """CROSS at the start of a turn opens the battle menu (later in a turn it is "End")."""
    ctl(op="press", buttons="CROSS", hold=2, gap=20)
    return menu_open(ctl)


def _target(ctl, caster, target, ms):
    alive = [m for m in ms if m["hp"] > 0]
    steps = (alive.index(target) - alive.index(caster)) % len(alive)
    for _ in range(steps):   # the cursor starts on the caster; RIGHT: the next member
        ctl(op="press", buttons="RIGHT", hold=2, gap=10)
    ctl(op="press", buttons="CIRCLE", hold=2, gap=30)


def heal(ctl, caster, target, ms):
    """Medica (Shion, 2 EP) or a Med Kit (the first item) on target.  Menu: ETHER, ITEM."""
    if not _open_menu(ctl):
        return False
    if caster["chara"] == SHION and caster["ep"] >= 2:
        ctl(op="press", buttons="CIRCLE", hold=2, gap=20)   # Ether -> Medica (first)
    else:
        ctl(op="press", buttons="DOWN", hold=2, gap=15)     # Item
        ctl(op="press", buttons="CIRCLE", hold=2, gap=20)   # -> Med Kit (first)
    ctl(op="press", buttons="CIRCLE", hold=2, gap=20)
    _target(ctl, caster, target, ms)
    return True


_turn_unit = None


def auto_fight(ctl):
    """The HUD's battle part (hudview.py): None without a HUD to read, else (auto_can, auto_on)."""
    g = getattr(ctl, "g", None)
    if g is None:
        return None
    if not hasattr(g, "hud"):
        import hudview
        g.hud = hudview.Hud(g)
    b = g.hud.read().get("battle")
    return (b["auto_can"], b["auto_on"]) if b else None


def turn(ctl, tick):
    """One input for the battle.  With the game's auto battle: L3 when it is off, else wait.  Without it: a turn starts
    when pManUnit names a new party member: then heal (anyone below HEAL_AT) or attack; inside a turn: the attack combo."""
    global _last, _turn_unit
    auto = auto_fight(ctl)
    if auto and auto[0]:
        if not auto[1]:
            ctl(op="press", buttons="L3", hold=2, gap=4)
            return "auto on"
        ctl(op="idle", n=10)
        return "auto"
    ms = members(ctl)
    me = acting(ctl, ms)
    if me is None:
        _last = None
        _turn_unit = None
        ctl(op="press", buttons="CIRCLE", hold=2, gap=8)   # messages; nobody of ours to command
        return "wait"
    unit = _u32(ctl, "pManUnit")
    if unit != _turn_unit:
        _turn_unit = unit
        ctl(op="idle", n=20)   # the command panel comes up
        os.makedirs(os.path.dirname(LOG), exist_ok=True)
        with open(LOG, "a") as f:
            f.write(f"turn {me['chara']}: " + " ".join(f"{m['chara']}:{m['hp']}/{m['max_hp']} ep{m['ep']}" for m in ms) + "\n")
        live = [m for m in ms if m["hp"] > 0]
        low = min(live, key=lambda m: m["hp"] / max(1, m["max_hp"]))
        global _hp_seen
        hp_now = tuple(m["hp"] for m in ms)
        if "_hp_seen" in globals() and any(a < b for a, b in zip(hp_now, _hp_seen)):
            _healed.clear()   # someone took damage: a new round of healing may start
        _hp_seen = hp_now
        if low["hp"] < HEAL_AT * low["max_hp"] and not _healed:
            _healed.add(me["chara"])
            if heal(ctl, me, low, ms):
                ctl(op="idle", n=90)
                return f"heal {low['chara']}"
    if menu_open(ctl):
        ctl(op="press", buttons="CROSS", hold=2, gap=12)
        return "close menu"
    ctl(op="press", buttons=("TRIANGLE", "SQUARE", "CIRCLE")[tick % 3], hold=2, gap=12)
    return "attack"
