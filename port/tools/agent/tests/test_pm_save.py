"""The native menu's Save commands (port/runtime/pcmenu/pm_save.c), against the game's memory and the files.

Needs [game] save_dir to point into the run's own folder (game={"save_dir": ...} for WinGame.start): the
test refuses to touch any other folder.
"""
import os
import re
import struct
import zlib

ROOM = "menu"
PCMENU = os.path.join(os.path.dirname(__file__), "..", "..", "..", "runtime", "pcmenu")
OK, DENIED, BAD = 0, 1, 2
IMAGE = 0x163B0
HEAD = 1024
PS2 = "BASLUS-20469Xeno"


def ops():
    pages = re.search(r"enum \{ (PM_PAGE_CORE = 0,.*?)\};", open(os.path.join(PCMENU, "pm.h"), encoding="utf-8").read(), re.S)[1]
    pages = re.findall(r"PM_PAGE_\w+", pages)
    src = open(os.path.join(PCMENU, "pm_save.h"), encoding="utf-8").read()
    return {n: pages.index(p) * 100 + int(i) for n, p, i in re.findall(r"(PM_SAVE_\w+) = PM_OP\((\w+), (\d+)\)", src)}


def game_sum(img):
    """file.c FileCheckSumGet: the checksum's own 8 bytes count as 0"""
    return sum((0 if 8 <= i < 16 else b) * i + 0x7CA for i, b in enumerate(img)) & 0xFFFFFFFFFFFFFFFF


def resum(img):
    img = bytearray(img)
    img[8:16] = struct.pack("<Q", game_sum(img))
    return bytes(img)


def parse(path):
    b = open(path, "rb").read()
    h = b[:HEAD]
    assert h[:8] == b"XSGSAVE1", path
    version, hsize, hcrc, ioff, isize, icrc = struct.unpack_from("<6I", h, 8)
    assert (version, hsize, isize) == (1, HEAD, IMAGE)
    assert zlib.crc32(h[:16] + bytes(4) + h[20:]) == hcrc, "header CRC"
    img = b[ioff:ioff + isize]
    assert zlib.crc32(img) == icrc, "image CRC"
    assert struct.unpack_from("<QQ", img) == (3, game_sum(img)), "the game's version and checksum"
    kind, flags = struct.unpack_from("<2i", h, 56)
    return {"img": img, "kind": kind, "flags": flags, "name": h[236:284].split(b"\0")[0].decode()}


def pad(d):
    return d + bytes(-len(d) % 1024)


def entry(mode, size, name, first=0):
    """A memory card folder entry, as in a .psu"""
    e = bytearray(512)
    struct.pack_into("<HxxI", e, 0, mode, size)
    struct.pack_into("<I", e, 0x10, first)
    e[0x40:0x40 + len(name)] = name.encode()
    return bytes(e)


def psu(name, img):
    return (entry(0x8427, 4, name) + entry(0x8427, 0, ".") + entry(0x8427, 0, "..")
            + entry(0x8497, 964, "icon.sys") + pad(bytes(964)) + entry(0x8497, len(img), name) + pad(img))


def card(saves, ecc):
    """An 8 MB memory card image of {name: image}"""
    n, alloc = 8192, 41
    cl = [bytes(1024)] * n
    fat = [0x7FFFFFFF] * (n - alloc)
    used = 0

    def put(data):
        nonlocal used
        data = pad(data)
        first, k = used, len(data) // 1024
        for i in range(k):
            cl[alloc + used + i] = data[i * 1024:i * 1024 + 1024]
            fat[used + i] = 0xFFFFFFFF if i == k - 1 else 0x80000000 | (used + i + 1)
        used += k
        return first

    put(bytes((2 + len(saves)) * 512))      # the root's clusters, filled in below
    root = [entry(0x8427, 2 + len(saves), "."), entry(0x8427, 0, "..")]
    for name, img in saves.items():
        f = put(img)
        d = put(entry(0x8427, 3, ".") + entry(0x8427, 0, "..") + entry(0x8497, len(img), name, f))
        root.append(entry(0x8427, 3, name, d))
    data = pad(b"".join(root))
    for i in range(len(data) // 1024):
        cl[alloc + i] = data[i * 1024:i * 1024 + 1024]
    fat += [0x7FFFFFFF] * (-len(fat) % 256)
    fats = len(fat) // 256
    assert 9 + fats <= alloc
    cl[8] = struct.pack("<256I", *([9 + i for i in range(fats)] + [0xFFFFFFFF] * (256 - fats)))
    for i in range(fats):
        cl[9 + i] = struct.pack("<256I", *fat[i * 256:i * 256 + 256])
    sb = bytearray(1024)
    sb[:28] = b"Sony PS2 Memory Card Format "
    struct.pack_into("<4H", sb, 0x28, 512, 2, 16, 0xFF00)
    struct.pack_into("<4I", sb, 0x30, n, alloc, n - alloc, 0)
    struct.pack_into("<I", sb, 0x50, 8)
    cl[0] = bytes(sb)
    raw = b"".join(cl)
    return b"".join(raw[i:i + 512] + bytes(16) for i in range(0, len(raw), 512)) if ecc else raw


def file_id(name):
    """pm_save.c id_of"""
    h = 2166136261
    for ch in name.encode():
        h = (h ^ ch) * 16777619 & 0xFFFFFFFF
    return h & 0x7FFFFFFF or 1


def state_of(img):
    """What a save holds of the game: all but the checksum and the PS2 picture, which are made for the file"""
    return img[:8] + img[16:0x15390] + img[0x16390:]


def save_data(g):
    """SaveData whole: more than the agent answers in one line (agent.c do_peek)"""
    at = g.addr("SaveData")
    return b"".join(g.peek(at + i, min(0x8000, IMAGE - i)) for i in range(0, IMAGE, 0x8000))


def setting(g, key, value):
    """A [game] setting, changed as an editor would: the game reads the file again by itself"""
    p = os.path.join(g.dir, "settings.ini")
    lines = [l for l in open(p, encoding="utf-8").read().split("\n") if l.split("=")[0].strip() != key]
    lines.insert(lines.index("[game]") + 1, f"{key} = {value}")
    with open(p, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    g.step(0, n=150)


def write(path, data):
    with open(path, "wb") as f:
        f.write(data)


def read(path):
    with open(path, "rb") as f:
        return f.read()


def test(g):
    op = {k[8:]: v for k, v in ops().items()}
    folder = g.peek(g.addr("g_save_dir"), 512).split(b"\0")[0].decode()
    inside = os.path.abspath(g.dir) + os.sep
    assert folder and os.path.abspath(folder).startswith(inside), f"set [game] save_dir inside {inside}; it is {folder!r}"
    save, loop = g.addr("SaveData"), g.addr("GameLoopState")

    def path(*f):
        return os.path.join(folder, *f)

    def files():
        return sorted(f for f in os.listdir(folder) if f.endswith(".xsgsave"))

    def refused(want, *cmd, **kw):
        before = files()
        code, _, msg = g.pm(*cmd, **kw)
        assert code == want and msg, (cmd, code, msg)
        assert files() == before, cmd
        return msg

    def good(*cmd, **kw):
        code, v, msg = g.pm(*cmd, **kw)
        assert code == OK, (cmd, code, msg)
        return v

    def set_path(p):
        b = p.replace(os.sep, "/").encode()
        good(op["PATH"], 0, text="")
        for at in range(0, len(b), 40):
            v = good(op["PATH"], at, text=b[at:at + 40].decode())
            assert v[0] == min(len(b), at + 40)

    # [game] save_anywhere = 0: a manual save away from a save point is refused, the quicksave is not
    setting(g, "save_anywhere", 0)
    assert "save point" in refused(DENIED, op["WRITE"], 0)
    pos = g.peek(g.u32("GameLoopState", 4) + 0x10, 16)
    saves = g.s32("SaveData", 0x10)
    quick = good(op["QUICK"])[0]
    assert quick == file_id("quick.xsgsave")
    q = parse(path("quick.xsgsave"))
    assert q["kind"] == 3 and q["flags"] & 4
    assert state_of(q["img"]) == state_of(save_data(g)), "the file has SaveData as it is"
    assert q["img"][0x10230:0x10240] == pos, "the player's position"
    assert struct.unpack_from("<I", q["img"], 0x10200)[0] == g.u32("GameLoopState", 0x18), "the scene"
    assert q["img"][0x15088:0x15090] == g.peek(g.addr("moneyBox"), 8)
    assert q["img"][0x10404:0x10404 + 0x180 * 32] == g.peek(g.addr("orgData"), 0x180 * 32)
    assert g.s32("SaveData", 0x10) == saves, "a quicksave does not count as a save"
    jpeg = q["img"][0x15390:0x16390].rstrip(b"\0")
    assert jpeg[:4] == b"\xff\xd8\xff\xe0" and jpeg[-2:] == b"\xff\xd9", "the PS2 picture"

    # a second one keeps the first as .bak
    old = read(path("quick.xsgsave"))
    good(op["QUICK"])
    assert read(path("quick.xsgsave.bak")) == old

    # an event is no time to save (its flag, poked)
    event = g.addr("s_nScriptEventActive")
    g.poke(event, struct.pack("<I", 1))
    try:
        refused(DENIED, op["QUICK"])
    finally:
        g.poke(event, bytes(4))

    # on a save symbol (the field loop's flag, poked): manual saves, names, writing over
    flags = g.u32("GameLoopState", 0x10)
    g.poke(loop + 0x10, struct.pack("<I", flags | 0x20000000))
    try:
        manual = good(op["WRITE"], 0, text="  First  ")[0]
        name = next(f for f in files() if file_id(f) == manual)
        m = parse(path(name))
        assert m["kind"] == 1 and not m["flags"] & 4 and m["name"] == "First"
        assert g.s32("SaveData", 0x10) == saves + 1
        good(op["WRITE"], manual)
        assert parse(path(name))["name"] == "First", "writing over keeps the name"
        refused(DENIED, op["WRITE"], quick)
        refused(BAD, op["WRITE"], 12345)
    finally:
        g.poke(loop + 0x10, struct.pack("<I", flags))

    # save_anywhere = 1: by hand wherever a quicksave is allowed, marked as made in the field
    setting(g, "save_anywhere", 1)
    f = good(op["WRITE"], 0, text="Field")[0]
    m = parse(path(next(n for n in files() if file_id(n) == f)))
    assert m["kind"] == 1 and m["flags"] & 4 and m["name"] == "Field"
    good(op["DELETE"], f)

    good(op["RENAME"], manual, text="Zweiter ü")
    assert parse(path(name))["name"] == "Zweiter ü"
    refused(BAD, op["RENAME"], 12345)
    v = good(op["DELETE"], manual)
    assert name not in files() and os.path.exists(path("deleted", name)) and os.path.exists(path("deleted", name + ".bak"))
    assert good(op["UNDELETE"], v[0])[0] == manual and name in files() and os.path.exists(path(name + ".bak"))
    refused(DENIED, op["UNDELETE"], 999)
    refused(BAD, op["DELETE"], 12345)

    # a damaged file is reported and left alone; without a .bak nothing can be done with it
    intact, kept = read(path(name)), read(path(name + ".bak"))
    bad = bytearray(intact)
    bad[HEAD + 5000] ^= 1
    write(path(name), bad)
    os.remove(path(name + ".bak"))
    good(op["REFRESH"])
    assert "damaged" in refused(DENIED, op["LOAD"], manual)
    refused(DENIED, op["RENAME"], manual, text="x")
    refused(DENIED, op["EXPORT"], manual)
    assert read(path(name)) == bad
    # with one, that is what is used: here, exported
    write(path(name + ".bak"), kept)
    good(op["REFRESH"])
    refused(DENIED, op["RENAME"], manual, text="x")
    write(path(name), intact)
    good(op["REFRESH"])

    # PS2 saves: a .psu; a card image with ECC; one without, holding a known, a damaged and a new save
    def variant(n):
        img = bytearray(q["img"])
        struct.pack_into("<i", img, 0x10, 1000 + n)
        return resum(img)

    imports = os.path.join(g.dir, "ps2")
    os.makedirs(imports, exist_ok=True)
    broken = bytearray(variant(9))
    broken[0x200] ^= 0xFF
    for f, data, want in (
            ("one.psu", psu(PS2 + "06", variant(1)), [1, 0, 0]),
            ("ecc.ps2", card({PS2 + "00": variant(2), PS2 + "41": variant(3)}, True), [2, 0, 0]),
            ("plain.ps2", card({PS2 + "00": variant(2), PS2 + "02": bytes(broken), PS2 + "07": variant(4)}, False), [1, 1, 1])):
        p = os.path.join(imports, f)
        write(p, data)
        set_path(p)
        assert list(good(op["IMPORT"])[:3]) == want, f
        assert read(p) == data, "the original is only read"
    got = {parse(path(f))["img"] for f in files() if f.startswith("ps2-")}
    assert {variant(i) for i in (1, 2, 3, 4)} <= got
    write(os.path.join(imports, "other.psu"), psu("BASLUS-20000OTHER", variant(5)))
    set_path(os.path.join(imports, "other.psu"))
    refused(DENIED, op["IMPORT"])
    set_path(os.path.join(imports, "nothing.ps2"))
    refused(DENIED, op["IMPORT"])
    refused(DENIED, op["PATH"], 400, text="gap")

    # out to a .psu
    v = good(op["EXPORT"], quick, 5)
    assert v[0] == 5
    out = read(path("export", PS2 + "04.psu"))
    assert out[0x40:0x52] == (PS2 + "04").encode()
    assert out[4 * 512:4 * 512 + IMAGE] == parse(path("quick.xsgsave"))["img"]
    refused(BAD, op["EXPORT"], quick, 100)

    # clear data is kept, never loaded
    clear = bytearray(variant(6))
    struct.pack_into("<h", clear, 0x10250, 10)
    p = os.path.join(imports, "clear.psu")
    write(p, psu(PS2 + "20", resum(clear)))
    set_path(p)
    have = set(files())
    good(op["IMPORT"])
    f = (set(files()) - have).pop()
    assert "Clear data" in refused(DENIED, op["LOAD"], file_id(f))
    refused(BAD, op["LOAD"], 12345)
    refused(BAD, op["LOAD"], quick, 7)

    # last: a load during the game sends it back to the title, which starts the save where it was made
    want = parse(path("quick.xsgsave"))["img"]
    v = good(op["LOAD"], 0, 1)
    assert list(v[:3]) == [2, 0, 1]
    assert g.until(lambda g: g.u32("s_nScriptCfTime") < 5, limit=3600), "the room did not start again"
    assert g.until(lambda g: g.u16("GameLoopState", 0x0C) == 2 and g.u32("s_nScriptCfTime") >= 1, limit=3600)
    assert g.peek(save + 0x10230, 16) == want[0x10230:0x10240]
    assert g.u32("GameLoopState", 0x18) == struct.unpack_from("<I", want, 0x10200)[0]
    assert g.peek(g.addr("moneyBox"), 8) == want[0x15088:0x15090]
