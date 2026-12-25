#!/usr/bin/env python3
"""The game's texts as .po files (gettext, UTF-8) for translators, and a check of a translation.

  xsg_text.py export ISO OUTDIR [--split]   scenes.po and umn.po (--split: one .po per disc file)
  xsg_text.py check  ISO FILE.po...         what a translation says that the disc does not have

A mod puts translated .po files in its text/ folder (port/docs/MODS.md); the game reads them as it
loads each file (port/runtime/mods_text.c).  msgctxt is the disc file, msgid the text as it is, msgstr
what it becomes; an empty msgstr leaves the text as it is.  The game's codes are written {XX} (hex):
keep them where they are, or the text loses its colour, pause or button.  A code is written with its
arguments in one pair of braces ({0C545448}: a colour); "{" itself is {7B}.

Texts covered: the scenes' dialogue and choices (scene\\*.evt), the U.M.N.'s talks (umn\\event*.txt),
mails and database pages (umn\\*.uml) and their list entries (umn\\header.lst, umn\\dbheader.lst).
The letters are read the way the port reads them: port/runtime/pcmenu/pm_common.c is parsed for the
game's font page and the JIS letters it knows, so this tool and the game agree on every text.
"""
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import xsg_files  # noqa: E402

PM_COMMON = os.path.join(HERE, "..", "..", "runtime", "pcmenu", "pm_common.c")


def c_value(tok):
    tok = tok.strip()
    if tok.startswith("'"):
        body = tok[1:-1]
        return ord(body[1]) if body.startswith("\\") else ord(body)
    if tok.startswith("PM_GLYPH"):
        return 0xE000   # a button: private use, stays a code
    return int(tok, 0)


def load_letters():
    src = open(PM_COMMON, encoding="utf-8").read()
    jis_fn = src[src.index("static unsigned jis("):]
    jis_fn = jis_fn[:jis_fn.index("\n}\n")]
    row1 = [(int(a, 16), c_value(b)) for a, b in re.findall(r"\{0x([0-9a-f]{4}), ((?:'(?:\\.|[^'])'|[^}])+)\}", jis_fn)]
    page_src = src[src.index("static const unsigned short font_page[] = {"):]
    page_src = page_src[page_src.index("{") + 1:page_src.index("};")]
    page = [c_value(t) for t in re.findall(r"'(?:\\.|[^'])'|0x[0-9a-fA-F]+|\d+", page_src)]
    return row1, page


ROW1, PAGE = load_letters()


def pair_letter(hi, lo):
    """pm_text of a two-byte code; 0 when it is no letter of its own (mods_text.c pair_letter)"""
    if hi >= 0xD8:
        return 0
    if hi >= 0xD0:
        i = (hi - 0xD0) * 94 + lo - 0xC1
        u = PAGE[i] if 0 <= i < len(PAGE) else ord("?")
    else:
        c = (hi & 0x7F) << 8 | (lo & 0x7F)
        if 0x2330 <= c <= 0x237A:
            u = c & 0x7F
        else:
            u = next((uni for j, uni in ROW1 if j == c), ord("?"))
    return 0 if u < 0x80 or 0xE000 <= u <= 0xF8FF else u


FIRST = {}
for _hi in range(0xA1, 0xD2):
    for _lo in range(0xA1, 0xFF):
        _u = pair_letter(_hi, _lo)
        if _u and _u not in FIRST:
            FIRST[_u] = _hi << 8 | _lo


SPCODE = None   # the sizes of the game's codes' arguments (xgl_font.c spcode_0), read off the disc's program


def load_spcode(disc):
    global SPCODE
    syms = open(os.path.join(HERE, "..", "..", "data", "syms", "ov01", "undefined_syms_auto.txt")).read()
    addr = int(re.search(r"^spcode_0 = (0x[0-9a-fA-F]+);", syms, re.M).group(1), 16)
    loc = disc.iso.find_root("SLUS_204.69", 0)
    elf = disc.iso.read(loc[0], loc[1])
    phoff, = struct.unpack_from("<I", elf, 0x1C)
    phnum, = struct.unpack_from("<H", elf, 0x2C)
    for i in range(phnum):
        _, off, vaddr, _, filesz = struct.unpack_from("<5I", elf, phoff + i * 32)
        if vaddr <= addr < vaddr + filesz:
            SPCODE = elf[off + addr - vaddr:off + addr - vaddr + 32]
            return
    sys.exit("spcode_0 is not in the program")


def step(b, i):
    """the bytes of the code or letter at b[i] (mods_text.c step)"""
    c = b[i]
    n = 1
    if c < 0x20 and c != 10:
        size = SPCODE[c]
        if size == 0xFF:
            arg = b[i + 1] if i + 1 < len(b) else 0
            if c == 8:
                size = 1 + sum((2, 2, 3, 2, 2, 0, 0, 0)[k] for k in range(8) if arg >> k & 1)
            elif c == 0x15:
                size = arg + 1
        n = 1 + size + (c == 0x1E)
    elif c >= 0x80:
        n = 2
    return min(n, len(b) - i)


def decode(b):
    """the game's bytes as a text is written (mods_text.c decode): a code with its arguments as one {...}"""
    out = []
    i = 0
    while i < len(b):
        c = b[i]
        if c == 10 or (0x20 <= c < 0x7F and c != 0x7B):
            out.append(chr(c))
            i += 1
            continue
        if c >= 0x80 and i + 1 < len(b):
            u = pair_letter(c, b[i + 1])
            if u and FIRST.get(u) == (c << 8 | b[i + 1]):
                out.append(chr(u))
                i += 2
                continue
        n = step(b, i) if c < 0x20 else 1
        out.append("{" + b[i:i + n].hex().upper() + "}")
        i += n
    return "".join(out)


def lines(b):
    """split at line breaks that are not a code's argument"""
    out, start, i = [], 0, 0
    while i < len(b):
        if b[i] == 10:
            out.append(b[start:i])
            start = i + 1
            i += 1
        else:
            i += step(b, i)
    out.append(b[start:])
    return out


def to_zero(b):
    i = 0
    while i < len(b) and b[i]:
        i += step(b, i)
    return b[:i]


def words(t):
    """a text somebody reads, not a name in the program"""
    if not re.search(r"[A-Za-z]", t) or re.search(r"\{[89A-F][0-9A-F]\}", t):
        return False
    if " " in t or "\n" in t:
        return True
    return bool(re.fullmatch(r"[A-Z][a-z']*[.!?]*|[A-Za-z'-]*[a-z][.!?]+|\.\.\.[A-Za-z'.!?-]*", t))


# ---- the files ----

def class_strings(c):
    if c[:4] != b"\xca\xfe\xba\xbe":
        return []
    n = struct.unpack_from(">H", c, 8)[0]
    p, i, utf, strs = 10, 1, {}, []
    while i < n:
        t = c[p]
        if t == 1:
            ln = struct.unpack_from(">H", c, p + 1)[0]
            utf[i] = c[p + 3:p + 3 + ln]
            p += 3 + ln
        elif t in (3, 4, 9, 10, 11, 12):
            p += 5
        elif t in (5, 6):
            p += 9
            i += 1
        elif t in (7, 8):
            if t == 8:
                strs.append(struct.unpack_from(">H", c, p + 1)[0])
            p += 3
        else:
            return []
        i += 1
    out = []
    for u in strs:
        s = utf.get(u, b"")
        if s.endswith(b"\0"):
            s = s[:-1]
        out.append(s)
    return out


def fl00_texts(d):
    if d[:4] != b"FL00":
        return []
    count = struct.unpack_from("<H", d, 0x12)[0]
    out = []
    for i in range(count):
        no, nl, do, dl = struct.unpack_from("<4I", d, 0x14 + i * 16)
        name = d[no:no + nl].decode("latin-1")
        for s in class_strings(d[do:do + dl]):
            t = decode(s)
            if words(t):
                out.append((t, name))
    return out


def msg_texts(d):
    out, p, speaker = [], 0, ""
    while True:
        m = d.find(b"<msg>", p)
        e = d.find(b"</msg>", m) if m >= 0 else -1
        if m < 0 or e < 0:
            return out
        ch = d.rfind(b"<char>", p, m)
        if ch >= 0:
            speaker = d[ch + 6:d.find(b"\n", ch)].strip().decode("latin-1")
        s = m + 5
        s += d[s:s + 1] == b"\r"
        s += d[s:s + 1] == b"\n"
        t = e
        t -= d[t - 1:t] == b"\n" and t > s
        t -= d[t - 1:t] == b"\r" and t > s
        out.append((decode(d[s:t]), speaker))
        p = t


def uml_texts(d):
    if d[:4] != b"UML\0":
        return []
    region = len(d)
    for i in range(8):
        at = struct.unpack_from("<I", d, 0x20 + i * 8)[0]
        if 0x60 <= at < region:
            region = at
    return [(decode(line), "") for line in lines(to_zero(d[0x60:region])) if re.search(rb"[A-Za-z]", line)]


def lst_texts(d):
    out, p = [], 0
    while p + 4 <= len(d):
        size = struct.unpack_from("<I", d, p)[0]
        if not size or size > len(d) - p - 4 or size < 0x64:
            break
        rest = d[p + 0x68:p + 4 + size].split(b"\0")
        for line in rest[:2]:
            if re.search(rb"[A-Za-z]", line):
                out.append((decode(line), "mail %d" % struct.unpack_from("<i", d, p + 4)[0]))
        p += size + 4
    return out


def has_texts(path):
    low = path.lower()
    return low.endswith((".evt", ".uml", "header.lst")) or (low.startswith("umn\\") and low.endswith(".txt"))


def texts_of(path, data):
    low = path.lower()
    if low.endswith(".evt"):
        return fl00_texts(data)
    if low.startswith("umn\\") and low.endswith(".txt"):
        return msg_texts(data)
    if low.endswith(".uml"):
        return uml_texts(data)
    if low.endswith("header.lst"):
        return lst_texts(data)
    return []


def area(path):
    return "scenes" if path.lower().endswith(".evt") else "umn"


# ---- .po ----

def po_quote(s):
    s = s.replace("\\", "\\\\").replace('"', '\\"').replace("\t", "\\t")
    lines = s.split("\n")
    parts = [l + "\\n" for l in lines[:-1]] + [lines[-1]]
    parts = [p for p in parts if p]
    if len(parts) <= 1:
        return '"%s"' % (parts[0] if parts else "")
    return '""\n' + "\n".join('"%s"' % p for p in parts)


HEADER = 'msgid ""\nmsgstr ""\n"Content-Type: text/plain; charset=UTF-8\\n"\n"Content-Transfer-Encoding: 8bit\\n"\n\n'


def write_po(path, entries):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(HEADER)
        for ctx, text, notes in entries:
            for n in notes:
                f.write("#. %s\n" % n)
            f.write("msgctxt %s\nmsgid %s\nmsgstr \"\"\n\n" % (po_quote(ctx), po_quote(text)))


def read_po(path):
    """(ctx, id, str, line) of each entry"""
    out, cur, into, line_no = [], {}, None, 0

    def unq(s):
        s = s.strip()[1:-1]
        return re.sub(r'\\(.)', lambda m: {"n": "\n", "t": "\t"}.get(m.group(1), m.group(1)), s)

    def flush():
        if "msgid" in cur and cur.get("msgid"):
            out.append((cur.get("msgctxt", ""), cur["msgid"], cur.get("msgstr", ""), cur["line"]))

    for n, l in enumerate(open(path, encoding="utf-8"), 1):
        l = l.strip()
        if not l or l.startswith("#"):
            continue
        m = re.match(r"(msgctxt|msgid|msgstr)\s+(\".*\")$", l)
        if m:
            if m.group(1) in ("msgctxt",) or (m.group(1) == "msgid" and "msgid" in cur and "msgctxt" not in cur):
                flush()
                cur = {}
            elif m.group(1) == "msgid" and "msgstr" in cur:
                flush()
                cur = {}
            into = m.group(1)
            cur[into] = unq(m.group(2))
            cur.setdefault("line", n)
        elif l.startswith('"') and into:
            cur[into] += unq(l)
    flush()
    return out


def main(argv):
    if len(argv) < 4 or argv[1] not in ("export", "check"):
        sys.exit(__doc__)
    disc = xsg_files.Disc(argv[2])
    load_spcode(disc)
    if argv[1] == "export":
        os.makedirs(argv[3], exist_ok=True)
        split = "--split" in argv
        groups, seen = {}, set()
        for path in sorted(disc.files):
            if not has_texts(path):
                continue
            for text, note in texts_of(path, disc.get(path)):
                if (path, text) in seen:
                    continue
                seen.add((path, text))
                key = path.replace("\\", "_") if split else area(path)
                groups.setdefault(key, []).append((path, text, [note] if note else []))
        for key, entries in sorted(groups.items()):
            write_po(os.path.join(argv[3], key + ".po"), entries)
            print("%s.po: %d texts" % (key, len(entries)))
        return
    problems = 0
    cache = {}
    for po in argv[3:]:
        for ctx, mid, mstr, line in read_po(po):
            path = next((p for p in disc.files if p.lower() == ctx.lower().replace("/", "\\")), None)
            where = "%s:%d" % (po, line)
            if not path:
                print("%s: %s is not a file on the disc" % (where, ctx))
                problems += 1
                continue
            if path not in cache:
                cache[path] = {t for t, _ in texts_of(path, disc.get(path))}
            if mid not in cache[path]:
                print("%s: %s has no such text: %r" % (where, ctx, mid[:60]))
                problems += 1
            elif mstr:
                want = re.findall(r"\{(?:[0-9A-F]{2})+\}", mid)
                have = re.findall(r"\{(?:[0-9A-F]{2})+\}", mstr)
                if sorted(want) != sorted(have):
                    print("%s: the codes differ (%s / %s): %r" % (where, "".join(want), "".join(have), mstr[:60]))
                    problems += 1
    print("%d problems" % problems)
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main(sys.argv)
