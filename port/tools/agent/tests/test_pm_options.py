"""The Game Options page of the native menu (port/runtime/pcmenu/pm_options.c): every op, done and refused.

The options are put back at the end.  The rules: port/docs/spec/options.md.
"""
import os
import re
import struct

ROOM = "menu"

PM = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "runtime", "pcmenu")
OK, DENIED, BAD = 0, 1, 2
SOUND, CURSOR, VIBRATION, RADAR, SCREEN, HDD = range(6)
RADAR_AT = 0x100A6


def ops():
    page = re.search(r"PM_PAGE_CORE = 0, (.*?)PM_PAGE_COUNT", open(os.path.join(PM, "pm.h")).read(), re.S).group(1)
    n = re.findall(r"PM_PAGE_\w+", page).index("PM_PAGE_OPTIONS") + 1
    src = open(os.path.join(PM, "pm_options.h")).read()
    return {k: n * 100 + int(v) for k, v in re.findall(r"PM_OPTIONS_(\w+) = PM_OP\(PM_PAGE_OPTIONS, (\d+)\)", src)}


def test(g):
    op = ops()
    assert sorted(op) == ["DEFAULTS", "SCREEN", "SET"], op
    save, pad = g.addr("SaveData"), g.addr("PadData")

    def options():
        """The options' bytes: 0x28 .. 0x47, and the radar's."""
        return g.peek(save + 0x28, 0x20) + g.peek(save + RADAR_AT, 1)

    def screen(): return struct.unpack("<hh", g.peek(save + 0x30, 4))

    def display():
        """DX and DY of the display register the game sets up (DispEnv, a sceGsDispEnv)."""
        d = g.u32("DispEnv", 0x18)
        return d & 0xFFF, d >> 12 & 0x7FF

    start = options()
    x0, y0 = screen()

    def put(name, *args):
        code, v, msg = g.pm(op[name], *args)
        assert code == OK, (name, args, code, msg)
        return v

    try:
        # option, its byte in SaveData, the byte for choice 0 and 1
        for i, at, values in ((SOUND, 0x28, (1, 0)), (CURSOR, 0x44, (0, 1)), (VIBRATION, 0x3C, (0, 1)),
                              (RADAR, RADAR_AT, (1, 0))):
            for choice in (1, 0, 1):
                before = options()
                assert put("SET", i, choice)[0] == choice
                assert g.u8(save + at) == values[choice], (i, choice)
                if i == VIBRATION:
                    assert g.u8(pad + 0x56) == g.u8(pad + 0xBE) == choice
                k = 0x20 if at == RADAR_AT else at - 0x28       # nothing else has changed
                after = options()
                assert after[:k] + after[k + 1:] == before[:k] + before[k + 1:], (i, choice)

        assert list(put("SCREEN", 0, 0)[:2]) == [0, 0]
        dx, dy = display()
        assert list(put("SCREEN", 3, -2)[:2]) == [3, -2] and screen() == (3, -2)
        assert display() == (dx + 15, dy - 2)
        assert list(put("SCREEN", 99, -99)[:2]) == [20, -20] and screen() == (20, -20)

        put("DEFAULTS")
        assert (g.u8(save + 0x28), g.u8(save + 0x44), g.u8(save + 0x3C), g.u8(save + RADAR_AT)) == (1, 0, 0, 1)
        assert g.u8(pad + 0x56) == g.u8(pad + 0xBE) == 0
        assert screen() == (0, 0) and display() == (dx, dy)

        before = options()
        code, _, msg = g.pm(op["SET"], HDD, 0)
        assert code == DENIED and "hard disk" in msg
        for args in ((SCREEN, 0), (6, 0), (-1, 0), (SOUND, 2), (SOUND, -1)):
            assert g.pm(op["SET"], *args)[0] == BAD, args
        assert options() == before
    finally:
        g.pm(op["SET"], SOUND, 0 if start[0] else 1)
        g.pm(op["SET"], CURSOR, 1 if start[0x44 - 0x28] else 0)
        g.pm(op["SET"], VIBRATION, 1 if start[0x3C - 0x28] else 0)
        g.pm(op["SET"], RADAR, 0 if start[0x20] else 1)
        g.pm(op["SCREEN"], x0, y0)
