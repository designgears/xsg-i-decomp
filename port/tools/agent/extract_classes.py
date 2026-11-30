"""Extract the game's script classes (Java class files, CAFEBABE) from the disc image.

    python3 -I extract_classes.py ISO OUTDIR

Each class is parsed far enough to find its end (constant pool, fields, methods, attributes)
and written as OUTDIR/<this_class>.class (duplicates get a numeric suffix).  The game runs
them on its own JVM (src/main/jni.c, init_class_db.c); the room scripts extend xeno.Stage.
"""
import mmap
import os
import struct
import sys


def class_end(m, i):
    p = i + 8
    (cp_count,) = struct.unpack_from(">H", m, p)
    p += 2
    utf = {}
    classes = {}
    k = 1
    while k < cp_count:
        tag = m[p]
        p += 1
        if tag == 1:
            (n,) = struct.unpack_from(">H", m, p)
            utf[k] = bytes(m[p + 2:p + 2 + n])
            p += 2 + n
        elif tag in (3, 4):
            p += 4
        elif tag in (5, 6):
            p += 8
            k += 1
        elif tag == 7:
            classes[k] = struct.unpack_from(">H", m, p)[0]
            p += 2
        elif tag in (8, 16, 19, 20):
            p += 2
        elif tag in (9, 10, 11, 12, 17, 18):
            p += 4
        elif tag == 15:
            p += 3
        else:
            return None, None
        k += 1
    _access, this, _super = struct.unpack_from(">HHH", m, p)
    p += 6
    (ni,) = struct.unpack_from(">H", m, p)
    p += 2 + 2 * ni

    def attrs(p):
        (na,) = struct.unpack_from(">H", m, p)
        p += 2
        for _ in range(na):
            (ln,) = struct.unpack_from(">I", m, p + 2)
            p += 6 + ln
        return p

    for _ in range(2):   # fields, then methods
        (nf,) = struct.unpack_from(">H", m, p)
        p += 2
        for _ in range(nf):
            p = attrs(p + 6)
    p = attrs(p)
    name = utf.get(classes.get(this), b"unknown").decode("latin-1")
    return p, name


def normalise(data):
    """The game's class files count a NUL terminator in every UTF-8 constant's length: rewrite
    the constant pool without it, so standard tools (javap) read them."""
    out = bytearray(data[:10])
    (cp_count,) = struct.unpack_from(">H", data, 8)
    p = 10
    k = 1
    while k < cp_count:
        tag = data[p]
        if tag == 1:
            (n,) = struct.unpack_from(">H", data, p + 1)
            s = data[p + 3:p + 3 + n]
            if s.endswith(b"\0"):
                s = s[:-1]
            out += bytes([1]) + struct.pack(">H", len(s)) + s
            p += 3 + n
        else:
            size = {3: 5, 4: 5, 5: 9, 6: 9, 7: 3, 8: 3, 16: 3, 19: 3, 20: 3, 9: 5, 10: 5, 11: 5, 12: 5, 17: 5, 18: 5, 15: 4}[tag]
            out += data[p:p + size]
            p += size
            if tag in (5, 6):
                k += 1
        k += 1
    out += data[p:]
    return bytes(out)


def main():
    iso, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    f = open(iso, "rb")
    m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    pos = 0
    n = bad = 0
    seen = {}
    while True:
        i = m.find(b"\xca\xfe\xba\xbe", pos)
        if i < 0:
            break
        pos = i + 4
        try:
            end, name = class_end(m, i)
        except (struct.error, IndexError):
            end = None
        if not end or end - i > 4 << 20:
            bad += 1
            continue
        safe = "".join(ch if ch.isalnum() or ch in "._-$" else "_" for ch in name.replace("/", "."))[:120] or "unknown"
        seen[safe] = seen.get(safe, 0) + 1
        fn = safe if seen[safe] == 1 else f"{safe}~{seen[safe]}"
        with open(os.path.join(out, fn + ".class"), "wb") as o:
            o.write(normalise(bytes(m[i:end])))
        n += 1
        pos = end
    print(n, "classes,", bad, "not parsed")


if __name__ == "__main__":
    main()
