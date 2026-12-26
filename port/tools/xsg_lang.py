#!/usr/bin/env python3
"""The port's own words in other languages (port/docs/TRANSLATING.md).  Plain Python 3, nothing to install.

    python3 port/tools/xsg_lang.py extract          the marked texts of the source -> port/assets/lang/xsg.pot
    python3 port/tools/xsg_lang.py merge [CODE..]   the template into port/assets/lang/<code>.po: new texts empty, gone ones kept
                                                    at the end as #~; says what is missing and what is no longer used
    python3 port/tools/xsg_lang.py check [FILE..]   .po files: placeholders that would be thrown out, plurals, broken entries;
                                                    then the source: texts on the screen that are not marked
    python3 port/tools/xsg_lang.py pretend [OUT]    the pretend language xx (every letter accented, 40 % longer, in brackets):
                                                    OUT, default port/build/lang/xx.po; put it in a mod as ui/xx.po
    python3 port/tools/xsg_lang.py new CODE NAME    a new language from the template ("de" "Deutsch")

Marks (port/runtime/xsg_lang.h): _("text"), N_("text") (a table's; translated where it is used), C_("context", "text"),
TN("one", "many", n), TF(buf, size, "format", ...), TFC(buf, size, "context", "format", ...), TFN(buf, size, n, "one",
"many", ...), and pm_deny(r, "format", ...) of the game's menus.  A comment just before a mark that begins "TR:" goes
to the translators.  Exceptions to the unmarked-text check: port/tools/xsg_lang_allow.txt.
"""
import os
import re
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
LANG = os.path.join(ROOT, "port", "assets", "lang")
POT = os.path.join(LANG, "xsg.pot")
ALLOW = os.path.join(ROOT, "port", "tools", "xsg_lang_allow.txt")

# where marks are looked for, and where a text on the screen must be marked
SCAN = ["port/gpu", "port/runtime"]
SKIP = ["port/gpu/engine/shaders", "port/runtime/win32"]
SCREEN = ["port/gpu/pcui", "port/gpu/ui", "port/runtime/pcmenu", "port/runtime/battle_text.c", "port/runtime/hud.c",
          "port/runtime/hud_agws.c", "port/runtime/hud_casino.c", "port/runtime/hud_marks.c", "port/runtime/hud_xenocard.c",
          "port/runtime/achievements.c", "port/gpu/once.cpp", "port/runtime/gpu_stop.cpp"]
# stays English (TRANSLATING.md): the credits, the names of keys and pads, the settings file, the log
NOT_SCREEN = ["port/gpu/pcui/crash.h", "port/gpu/pcui/icons.h",
              "port/runtime/pcmenu/pm_progress_table.h", "port/runtime/pcmenu/pm_shop_where.h", "port/runtime/pcmenu/pm_shop_only.h"]

# mark: (arguments that are texts: (context, singular, plural) by position, None: none), whether it is a format
MARKS = {
    "_": ((None, 0, None), False),
    "N_": ((None, 0, None), False),
    "C_": ((0, 1, None), False),
    "NC_": ((0, 1, None), False),
    "NN_": ((None, 0, 1), False),   # a table's plural pair: TN(one, many, n) where used
    "TN": ((None, 0, 1), False),
    "TF": ((None, 2, None), True),
    "TFC": ((2, 3, None), True),
    "TFN": ((None, 3, 4), True),
    "pm_deny": ((None, 1, None), True),
    "TS": ((None, 0, None), True),
    "TNS": ((None, 1, 2), True),
    "XSG_ISO_SAY": ((None, 2, None), True),   # xsg_iso_check.h: TF on the setup screen, snprintf in the game
}

PUA = re.compile("[\ue000-\uf8ff]")


# ------------------------------------------------------------------ C and C++ source
class Tok:
    __slots__ = ("kind", "text", "line", "value", "comment", "pos")

    def __init__(self, kind, text, line, value=None, comment=None, pos=None):
        self.kind, self.text, self.line, self.value, self.comment = kind, text, line, value, comment
        self.pos = pos   # where it begins in the file (None in a macro's body)


def c_string(body, cpp):
    """The bytes of a C string literal's inside"""
    out = bytearray()
    i = 0
    while i < len(body):
        c = body[i]
        if c != "\\":
            out += c.encode("utf-8")
            i += 1
            continue
        i += 1
        e = body[i] if i < len(body) else ""
        i += 1
        simple = {"n": 10, "t": 9, "r": 13, "a": 7, "b": 8, "f": 12, "v": 11, "\\": 92, '"': 34, "'": 39, "?": 63}
        if e in simple:
            out.append(simple[e])
        elif e == "x":
            j = i
            while j < len(body) and body[j] in "0123456789abcdefABCDEF":
                j += 1
            out.append(int(body[i:j] or "0", 16) & 255)
            i = j
        elif e in "01234567":
            j = i
            while j < len(body) and j < i + 2 and body[j] in "01234567":
                j += 1
            out.append(int(e + body[i:j], 8) & 255)
            i = j
        elif e in "uU":
            n = 4 if e == "u" else 8
            out += chr(int(body[i:i + n], 16)).encode("utf-8")
            i += n
        else:
            out += e.encode("utf-8")
    return bytes(out)


def tokens(src, cpp):
    """identifiers, strings, punctuation; comments are kept on the token after them"""
    toks = []
    i, line, n = 0, 1, len(src)
    pending = []
    at_line_start = True
    while i < n:
        c = src[i]
        if c == "\n":
            line += 1
            i += 1
            at_line_start = True
            continue
        if c in " \t\r\f\v":
            i += 1
            continue
        if c == "#" and at_line_start:   # a preprocessor line: #include "x" is no text
            j, first = i, line
            while j < n and src[j] != "\n":
                if src[j] == "\\" and j + 1 < n and src[j + 1] == "\n":
                    line += 1
                    j += 1
                j += 1
            body = src[i:j]
            if re.match(r"#\s*define\b", body):   # a macro's body is source too
                sub = tokens(re.sub(r"\\\n", " \n", body[1:]), cpp)
                for t in sub:
                    t.line += first - 1
                    t.pos = None
                toks += sub
            i = j
            continue
        at_line_start = False
        if src.startswith("//", i):
            j = src.find("\n", i)
            j = n if j < 0 else j
            pending.append(src[i + 2:j].strip())
            i = j
            continue
        if src.startswith("/*", i):
            j = src.find("*/", i + 2)
            j = n if j < 0 else j
            text = src[i + 2:j]
            line += text.count("\n")
            pending.append(" ".join(l.strip(" *") for l in text.split("\n")).strip())
            i = j + 2
            continue
        m = re.match(r'(?:u8|u|U|L)?R"([^ ()\\]{0,16})\(', src[i:i + 24]) if cpp else None
        if m:   # a raw string
            end = src.find(")" + m.group(1) + '"', i + m.end())
            end = n if end < 0 else end
            body = src[i + m.end():end]
            toks.append(Tok("str", src[i:end], line, body.encode("utf-8"), pending, i))
            pending = []
            line += body.count("\n")
            i = end + len(m.group(1)) + 2
            continue
        m = re.match(r'(?:u8|u|U|L)?"', src[i:i + 3])
        if m and (m.group(0) == '"' or not (i and (src[i - 1].isalnum() or src[i - 1] == "_"))):
            j = i + m.end()
            while j < n and src[j] != '"':
                if src[j] == "\\":
                    j += 1
                elif src[j] == "\n":
                    break
                j += 1
            toks.append(Tok("str", src[i:j + 1], line, c_string(src[i + m.end():j], cpp), pending, i))
            pending = []
            i = j + 1
            continue
        if c == "'":
            j = i + 1
            while j < n and src[j] != "'":
                if src[j] == "\\":
                    j += 1
                j += 1
            toks.append(Tok("chr", src[i:j + 1], line, None, pending))
            pending = []
            i = j + 1
            continue
        m = re.match(r"[A-Za-z_]\w*|\d[\w.]*|::|->|\S", src[i:i + 200])
        t = m.group(0)
        toks.append(Tok("id" if (t[0].isalpha() or t[0] == "_") else "p", t, line, None, pending, i))
        pending = []
        i += len(t)
    return toks


def args_of(toks, k):
    """toks[k] is "(": the arguments to its ")", as lists of tokens, and the index after it"""
    depth, cur, out = 0, [], []
    i = k
    while i < len(toks):
        t = toks[i]
        if t.kind == "p" and t.text in "([{":
            depth += 1
            if depth > 1:
                cur.append(t)
        elif t.kind == "p" and t.text in ")]}":
            depth -= 1
            if depth == 0:
                out.append(cur)
                return out, i + 1
            cur.append(t)
        elif t.kind == "p" and t.text == "," and depth == 1:
            out.append(cur)
            cur = []
        else:
            cur.append(t)
        i += 1
    return out, i


def literal(arg):
    """an argument that is one string (adjacent literals joined), else None"""
    if arg and all(t.kind == "str" for t in arg):
        return b"".join(t.value for t in arg).decode("utf-8", "replace")
    return None


def files(where):
    for w in where:
        p = os.path.join(ROOT, w)
        if os.path.isfile(p):
            yield w
            continue
        for d, subs, names in os.walk(p):
            rel = os.path.relpath(d, ROOT).replace(os.sep, "/")
            if any(rel == s or rel.startswith(s + "/") for s in SKIP):
                subs[:] = []
                continue
            subs.sort()
            for name in sorted(names):
                if name.endswith((".c", ".cpp", ".h", ".inl")):
                    yield rel + "/" + name


def read_src(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8", errors="replace") as f:
        return f.read()


class Msg:
    def __init__(self, ctx, id, plural):
        self.ctx, self.id, self.plural = ctx, id, plural
        self.where, self.notes, self.fmt = [], [], False
        self.str = []            # translations (one, or one per plural form)
        self.flags, self.tcomments, self.obsolete = set(), [], False

    def key(self):
        return (self.ctx, self.id)


def collect():
    msgs = {}
    for rel in files(SCAN):
        toks = tokens(read_src(rel), rel.endswith((".cpp", ".h", ".inl")))
        for k, t in enumerate(toks):
            if t.kind != "id" or t.text not in MARKS or k + 1 >= len(toks) or toks[k + 1].text != "(":
                continue
            if k and toks[k - 1].text in (".", "->", "::") and t.text != "_":
                continue
            if k and toks[k - 1].kind == "id" and toks[k - 1].text in ("int", "define", "void", "static"):
                continue   # its declaration
            (ci, si, pi), fmt = MARKS[t.text]
            args, _ = args_of(toks, k + 1)
            if len(args) <= max(x for x in (ci, si, pi) if x is not None):
                continue
            s = literal(args[si])
            if s is None:
                continue   # a table's text, marked where it stands
            ctx = literal(args[ci]) if ci is not None else None
            plural = literal(args[pi]) if pi is not None else None
            if (ci is not None and ctx is None) or (pi is not None and plural is None) or not s:
                continue
            m = msgs.get((ctx, s))
            if not m:
                m = msgs[(ctx, s)] = Msg(ctx, s, plural)
            elif plural and not m.plural:
                m.plural = plural
            m.where.append(f"{rel}:{t.line}")
            m.fmt |= fmt
            for c in t.comment or []:
                if c.startswith("TR:") and c[3:].strip() not in m.notes:
                    m.notes.append(c[3:].strip())
            for a in args:   # a TR: comment inside the call
                for x in a:
                    for c in x.comment or []:
                        if c.startswith("TR:") and c[3:].strip() not in m.notes:
                            m.notes.append(c[3:].strip())
    return msgs


# ------------------------------------------------------------------ printf placeholders (as lang.c parse_specs)
SPEC = re.compile(r"%(?:(\d+)\$)?([-+ #0]*)(\*(?:\d+\$)?|\d+)?(?:\.(\*(?:\d+\$)?|\d*))?(hh|ll|[hlzjtL])?([diouxXcfFeEgGaAspn%])")


def specs(s):
    """{argument: kind}, or None when it is no format lang.c would print"""
    kinds, nxt, positional = {}, 1, None
    i = 0
    while True:
        j = s.find("%", i)
        if j < 0:
            break
        m = SPEC.match(s, j)
        if not m:
            return None
        i = m.end()
        if m.group(6) == "%":
            if m.group(0) != "%%":
                return None
            continue
        pos, flags, width, prec, size, conv = m.groups()
        pos_here = pos is not None
        if positional is None:
            positional = pos_here
        elif positional != pos_here:
            return None

        def take(star):
            nonlocal nxt
            if positional:
                p = re.match(r"\*(\d+)\$", star)
                if not p:
                    return None
                return int(p.group(1))
            if star != "*":
                return None
            nxt += 1
            return nxt - 1

        for star in (width, prec):
            if star and star.startswith("*"):
                a = take(star)
                if a is None or kinds.get(a, "int") != "int":
                    return None
                kinds[a] = "int"
        if conv == "n":
            return None
        if conv in "diouxXc":
            if conv == "c" and size:
                return None
            kind = {None: "int", "hh": "int", "h": "int", "l": "long", "ll": "llong", "z": "size", "j": "imax", "t": "ptrdiff"}.get(size)
        elif conv in "fFeEgGaA":
            kind = {None: "double", "l": "double", "L": "ldouble"}.get(size)
        elif conv == "s":
            kind = None if size else "str"
        else:
            kind = None if size else "ptr"
        if not kind:
            return None
        a = int(pos) if positional else nxt
        if not positional:
            nxt += 1
        if a < 1 or a > 16 or kinds.get(a, kind) != kind:
            return None
        kinds[a] = kind
    if kinds and sorted(kinds) != list(range(1, max(kinds) + 1)):
        return None
    return kinds


def fits(english, tr, plural):
    e, t = specs(english), specs(tr)
    if e is None or t is None:
        return False
    if any(e.get(a) != k for a, k in t.items()):
        return False
    used = set(a for a in t)
    return plural or used == set(e)


# ------------------------------------------------------------------ .po files
def po_quote(s):
    out = s.replace("\\", "\\\\").replace('"', '\\"').replace("\t", "\\t").replace("\r", "\\r")
    parts = out.split("\n")
    if len(parts) == 1:
        return '"' + out + '"'
    lines = [p + "\\n" for p in parts[:-1]] + ([parts[-1]] if parts[-1] else [])
    return '""\n' + "\n".join('"' + l + '"' for l in lines)


def po_unquote(lines):
    out = []
    for l in lines:
        l = l.strip()
        if not (l.startswith('"') and l.endswith('"') and len(l) >= 2):
            raise ValueError("not a quoted string: " + l)
        out.append(c_string(l[1:-1], False))
    return b"".join(out).decode("utf-8")


def read_po(path):
    """(header text, [Msg]) of a .po file; obsolete entries kept"""
    with open(path, encoding="utf-8") as f:
        text = f.read()
    msgs, header = [], ""
    for block in re.split(r"\n\s*\n", text.strip("\n")):
        m = Msg(None, None, None)
        field, buf, fields = None, [], {}
        lines = block.split("\n")
        for raw in lines:
            line = raw
            if line.startswith("#~"):
                m.obsolete = True
                line = line[2:].lstrip()
                if not line:
                    continue
            elif line.startswith("#"):
                if line.startswith("#,"):
                    m.flags |= set(f.strip() for f in line[2:].split(",") if f.strip())
                elif line.startswith("#."):
                    m.notes.append(line[2:].strip())
                elif line.startswith("#:"):
                    m.where += line[2:].split()
                elif not line.startswith(("#|",)):
                    m.tcomments.append(line[1:].strip() if len(line) > 1 else "")
                continue
            mm = re.match(r"(msgctxt|msgid_plural|msgid|msgstr(?:\[\d\])?)\s+(.*)", line)
            if mm:
                if field:
                    fields[field] = buf
                field, buf = mm.group(1), [mm.group(2)]
            elif line.strip().startswith('"') and field:
                buf.append(line)
            elif line.strip():
                raise ValueError(f"{path}: a line this cannot read: {raw}")
        if field:
            fields[field] = buf
        if "msgid" not in fields:
            continue
        m.ctx = po_unquote(fields["msgctxt"]) if "msgctxt" in fields else None
        m.id = po_unquote(fields["msgid"])
        m.plural = po_unquote(fields["msgid_plural"]) if "msgid_plural" in fields else None
        if m.plural is None:
            m.str = [po_unquote(fields.get("msgstr", ['""']))]
        else:
            k = 0
            while f"msgstr[{k}]" in fields:
                m.str.append(po_unquote(fields[f"msgstr[{k}]"]))
                k += 1
        if m.id == "" and m.ctx is None:
            header = m.str[0] if m.str else ""
            continue
        msgs.append(m)
    return header, msgs


def write_po(path, header, msgs, template=False, header_comment=""):
    out = []
    if header_comment:
        out.append(header_comment.rstrip("\n"))
    if template:
        out.append("#, fuzzy")
    out.append('msgid ""')
    out.append("msgstr " + po_quote(header))
    out.append("")
    for m in msgs:
        pre = "#~ " if m.obsolete else ""
        for c in m.tcomments:
            out.append("# " + c if c else "#")
        if not m.obsolete:
            for c in m.notes:
                out.append("#. " + c)
            if m.where:
                line = "#:"
                for w in m.where:
                    if len(line) + len(w) > 110:
                        out.append(line)
                        line = "#:"
                    line += " " + w
                out.append(line)
            flags = sorted(m.flags)
            if flags:
                out.append("#, " + ", ".join(flags))

        def field(name, value):
            q = po_quote(value).split("\n")
            out.append(pre + name + " " + q[0])
            out.extend(pre + l for l in q[1:])

        if m.ctx is not None:
            field("msgctxt", m.ctx)
        field("msgid", m.id)
        if m.plural is not None:
            field("msgid_plural", m.plural)
            strs = m.str or ["", ""]
            for k, s in enumerate(strs):
                field(f"msgstr[{k}]", s)
        else:
            field("msgstr", m.str[0] if m.str else "")
        out.append("")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out))


def header_field(header, name):
    m = re.search(r"^" + re.escape(name) + r":\s*(.*)$", header, re.M)
    return m.group(1).strip() if m else None


def nplurals(header):
    pf = header_field(header, "Plural-Forms") or ""
    m = re.search(r"nplurals\s*=\s*(\d+)", pf)
    return int(m.group(1)) if m else 2


TEMPLATE_HEADER = (
    "Project-Id-Version: xsg\n"
    "Language: \n"
    "X-Language-Name: \n"
    "MIME-Version: 1.0\n"
    "Content-Type: text/plain; charset=UTF-8\n"
    "Content-Transfer-Encoding: 8bit\n"
    "Plural-Forms: nplurals=2; plural=(n != 1);\n")
TEMPLATE_COMMENT = ("# The port's own words: menus, the HUD, notices (port/docs/TRANSLATING.md).\n"
                    "# Made by port/tools/xsg_lang.py extract: do not edit; translate a copy (xsg_lang.py new CODE NAME).")


def pua_note(s):
    if PUA.search(s):
        return "A sign in \\uE000-\\uF8FF is a button's picture: keep it, where it fits the sentence."
    return None


def extract():
    msgs = collect()
    out = []
    for key in sorted(msgs, key=lambda k: (msgs[k].where[0].split(":")[0], int(msgs[k].where[0].split(":")[1]))):
        m = msgs[key]
        if m.fmt:
            m.flags.add("c-format")
        elif "%" in m.id:
            m.flags.add("no-c-format")
        note = pua_note(m.id)
        if note:
            m.notes.append(note)
        out.append(m)
    write_po(POT, TEMPLATE_HEADER, out, template=True, header_comment=TEMPLATE_COMMENT)
    print(f"{os.path.relpath(POT, ROOT)}: {len(out)} texts")
    return out


def merge(codes):
    _, tmpl = read_po(POT)
    tkeys = {m.key(): m for m in tmpl}
    paths = [os.path.join(LANG, c + ".po") for c in codes] if codes else sorted(
        os.path.join(LANG, f) for f in os.listdir(LANG) if f.endswith(".po"))
    for path in paths:
        header, old = read_po(path)
        have = {m.key(): m for m in old}
        n = nplurals(header)
        out, missing = [], 0
        for t in tmpl:
            o = have.get(t.key())
            m = Msg(t.ctx, t.id, t.plural)
            m.where, m.notes, m.flags = t.where, t.notes, set(t.flags)
            if o and not o.obsolete:
                m.tcomments = o.tcomments
                m.flags |= o.flags & {"fuzzy"}
                if (o.plural is None) == (t.plural is None):
                    m.str = o.str
            if not m.str:
                m.str = [""] * (n if t.plural is not None else 1)
            elif t.plural is not None and len(m.str) < n:
                m.str += [""] * (n - len(m.str))
            if not any(m.str):
                missing += 1
            out.append(m)
        gone = [o for o in old if o.key() not in tkeys and any(o.str)]
        for o in gone:
            o.obsolete = True
        write_po(path, header, out + gone)
        print(f"{os.path.relpath(path, ROOT)}: {len(out) - missing} of {len(out)} translated, {missing} missing, {len(gone)} no longer used")


# ------------------------------------------------------------------ check
def check_po(path):
    bad = 0
    try:
        header, msgs = read_po(path)
    except (ValueError, UnicodeDecodeError) as e:
        print(f"{path}: {e}")
        return 1
    n = nplurals(header)
    if not header_field(header, "X-Language-Name"):
        print(f"{path}: no X-Language-Name (the language's name in itself, as the list shows it)")
        bad += 1
    for m in msgs:
        if m.obsolete or "fuzzy" in m.flags:
            continue
        english = m.plural if m.plural is not None else m.id
        for k, s in enumerate(m.str):
            if not s:
                continue
            fmt = "c-format" in m.flags or (specs(m.id) and "%" in m.id and "no-c-format" not in m.flags)
            if fmt and not fits(english, s, m.plural is not None):
                print(f"{path}: \"{m.id}\" -> \"{s}\": the placeholders differ from the English: it would show in English")
                bad += 1
            if PUA.findall(m.id) and sorted(PUA.findall(s)) != sorted(PUA.findall(m.id)) and m.plural is None:
                print(f"{path}: \"{m.id}\": a button's picture is missing or added in \"{s}\"")
                bad += 1
            if m.id.endswith("\n") != s.endswith("\n"):
                print(f"{path}: \"{m.id}\": ends with a line break and its translation not, or the other way round")
                bad += 1
        if m.plural is not None and any(m.str) and len(m.str) != n:
            print(f"{path}: \"{m.id}\": {len(m.str)} plural forms, Plural-Forms says {n}")
            bad += 1
    return bad


def check_source(msgs):
    """texts that would be on the screen but are not marked; plural pairs whose placeholders differ"""
    bad = 0
    for m in msgs.values():
        if m.plural is not None:
            one, many = specs(m.id), specs(m.plural)
            if one is None or many is None or any(many.get(a) != k for a, k in one.items()):
                print(f"{m.where[0]}: \"{m.id}\" / \"{m.plural}\": the singular's placeholders are not the plural's")
                bad += 1
    allow = set()
    if os.path.exists(ALLOW):
        with open(ALLOW, encoding="utf-8") as f:
            for l in f:
                l = l.rstrip("\n")
                if l and not l.startswith("#"):
                    allow.add(l)
    LOGS = {"fprintf", "printf", "xsg_logf", "pm_bad", "Log", "say", "puts", "fputs", "perror", "LogF", "XSG_TRACE", "dbg", "eprintf",
            "assert", "static_assert", "TRACE", "XSG_WARN", "warn", "Warn", "logf", "log_line", "xsg_log", "Trace", "DLOG"}
    KEYS = {"Get", "GetInt", "GetBool", "Set", "CStr", "Find", "Hold", "xsg_cfg", "xsg_cfg_int", "xsg_cfg_on", "xsg_cfg_hold",
            "strcmp", "strncmp", "strcasecmp", "strncasecmp", "strstr", "fopen", "getenv", "Key", "In", "Again", "Ease", "Since",
            "Frame", "dlsym", "SDL_GetHint", "SDL_SetHint", "Raw", "TargetMask", "Press", "PreviewPress", "Since", "Gamepad",
            "xsg_mods_find", "xsg_mods_cfg", "from", "Jump", "LoadLibraryA", "GetProcAddress", "dlopen", "sscanf", "strftime", "Sym", "Is"}
    for rel in files(SCREEN):
        if rel in NOT_SCREEN:
            continue
        toks = tokens(read_src(rel), rel.endswith((".cpp", ".h", ".inl")))
        skip_until = -1
        for k, t in enumerate(toks):
            if k < skip_until:
                continue
            if t.kind == "id" and k + 1 < len(toks) and toks[k + 1].text == "(":
                if t.text in MARKS or t.text in LOGS or t.text in KEYS:
                    _, end = args_of(toks, k + 1)
                    skip_until = end
                    continue
            if t.kind != "str":
                continue
            if k and toks[k - 1].kind == "str":
                continue
            j = k
            while j + 1 < len(toks) and toks[j + 1].kind == "str":
                j += 1
            s = b"".join(x.value for x in toks[k:j + 1]).decode("utf-8", "replace")
            prev = toks[k - 1].text if k else ""
            nxt = toks[j + 1].text if j + 1 < len(toks) else ""
            if prev in ("==", "!=") or nxt in ("==", "!="):
                continue   # a comparison: a key
            if prev == "[" or (prev == "(" and k > 1 and toks[k - 2].text in ("operator",)):
                continue
            letters = re.sub(r"%[-+ #0-9.*]*[a-zA-Z]|\\[ntr]|[\ue000-\uf8ff]", "", s)
            words = re.findall(r"[A-Za-z]{2,}", letters)
            if not words:
                continue
            looks = (" " in letters.strip() or re.match(r"^[A-Z][a-z]", letters.strip()) or letters.rstrip().endswith((".", "?", "!", ":")))
            if not looks:
                continue
            if re.fullmatch(r"[a-z0-9_]+(\.[a-z0-9_]+)+|[a-z_][a-z0-9_]*|[\w./\\-]+\.(png|ttf|po|txt|ini|bin|cap|pss|json|dat|xtx)", s):
                continue   # a setting's key, a file
            ident = f"{rel}: {s}"
            if ident in allow or f"*: {s}" in allow or f"{rel}: *" in allow:
                continue
            print(f"{rel}:{t.line}: not marked: \"{s}\"")
            bad += 1
    return bad


def check(paths):
    bad = 0
    for p in paths or sorted(os.path.join(LANG, f) for f in os.listdir(LANG) if f.endswith(".po")):
        bad += check_po(p)
    if not paths:
        bad += check_source(collect())
    print("fine" if not bad else f"{bad} to look at")
    return 1 if bad else 0


# ------------------------------------------------------------------ the pretend language
ACCENT = dict(zip("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ",
                  "àbçďèƒĝĥìĵķĺmñòþqŕśţùvŵxýźÀBÇĎÈFĜĤÌĴĶĹMÑÒÞQŔŚŢÙVŴXÝŹ"))
TOKEN = re.compile(r"%(?:\d+\$)?[-+ #0]*(?:\*(?:\d+\$)?|\d+)?(?:\.(?:\*(?:\d+\$)?|\d*))?(?:hh|ll|[hlzjtL])?[diouxXcfFeEgGaAsp%]"
                   r"|[\ue000-\uf8ff]|\{[0-9A-F]{2}\}|\n")


def pretend_one(s):
    if s in (".", ","):
        return s
    parts, at, letters = [], 0, 0
    for m in TOKEN.finditer(s):
        parts.append(("t", s[at:m.start()]))
        parts.append(("k", m.group(0)))
        at = m.end()
    parts.append(("t", s[at:]))
    out = []
    for kind, p in parts:
        if kind == "k":
            out.append(p)
        else:
            letters += sum(c.isalpha() for c in p)
            out.append("".join(ACCENT.get(c, c) for c in p))
    text = "".join(out)
    extra = max(1, round(len(s) * 0.4))
    filler = "ŵàŕţ ôñè ţŵô ţĥŕèè ƒôùŕ ƒìvè śìx śèvèñ èìĝĥţ ñìñè ţèñ "
    pad = (filler * (extra // len(filler) + 1))[:extra].rstrip()
    lines = text.split("\n")
    lines[-1] = lines[-1] + (" " if " " in s and pad else "") + pad if lines[-1] or len(lines) == 1 else lines[-1]
    return "[" + "\n".join(lines) + "]"


def pretend(out):
    _, tmpl = read_po(POT)
    msgs = []
    for t in tmpl:
        m = Msg(t.ctx, t.id, t.plural)
        m.flags = set(t.flags)
        m.str = [pretend_one(t.id)] if t.plural is None else [pretend_one(t.id), pretend_one(t.plural)]
        msgs.append(m)
    header = TEMPLATE_HEADER.replace("Language: \n", "Language: xx\n").replace("X-Language-Name: \n", "X-Language-Name: [Þŕèţèñď]\n")
    write_po(out, header, msgs, header_comment="# The pretend language (xsg_lang.py pretend): to find texts that are cut off or not marked.")
    print(f"{out}: {len(msgs)} texts")


def new(code, name):
    _, tmpl = read_po(POT)
    path = os.path.join(LANG, code + ".po")
    if os.path.exists(path):
        sys.exit(f"{path} is there already: merge it")
    header = TEMPLATE_HEADER.replace("Language: \n", f"Language: {code}\n").replace("X-Language-Name: \n", f"X-Language-Name: {name}\n")
    for m in tmpl:
        m.str = [""] if m.plural is None else ["", ""]
    write_po(path, header, tmpl)
    print(f"{path}: {len(tmpl)} texts to translate; set Plural-Forms for {code}")


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 0
    cmd, rest = argv[0], argv[1:]
    if cmd == "extract":
        extract()
    elif cmd == "merge":
        merge(rest)
    elif cmd == "check":
        return check(rest)
    elif cmd == "pretend":
        pretend(rest[0] if rest else os.path.join(ROOT, "port", "build", "lang", "xx.po"))
    elif cmd == "new" and len(rest) == 2:
        new(*rest)
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
