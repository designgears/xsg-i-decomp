/* Is a mod's font safe to give to stb_truetype (Dear ImGui's atlas)?  stb trusts the file: it follows its offsets
   without looking at the size, reads a CFF font as if it were 512 MB long and draws a composite glyph that names
   itself until the stack runs out, so a damaged or cut-short download would crash xsg-gpu at every start.  This
   walks what stb reads, the same way, and says no when any of it lies outside the file or the table it belongs to,
   or when a glyph is too large to pack.  Real fonts pass; port/tests/fuzz/fuzz_font.cpp tries damaged ones. */
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <vector>

namespace {

struct Font {
    const unsigned char* d;
    size_t n;
    uint16_t u16(size_t at) const { return at + 2 <= n ? uint16_t(d[at] << 8 | d[at + 1]) : 0; }
    int16_t s16(size_t at) const { return int16_t(u16(at)); }
    uint32_t u32(size_t at) const { return at + 4 <= n ? uint32_t(d[at]) << 24 | uint32_t(d[at + 1]) << 16 | uint32_t(d[at + 2]) << 8 | d[at + 3] : 0; }
};

struct Table { size_t at = 0, len = 0; bool found = false; };

/* the first table of this tag, as stb's stbtt__find_table takes it */
Table Find(const Font& f, const char* tag) {
    Table t;
    const unsigned count = f.u16(4);
    for (unsigned i = 0; i < count; i++) {
        const size_t rec = 12 + size_t(i) * 16;
        if (!std::memcmp(f.d + rec, tag, 4)) {
            t.at = f.u32(rec + 8), t.len = f.u32(rec + 12), t.found = true;
            return t;
        }
    }
    return t;
}

bool Inside(const Table& t, size_t at, size_t len) { return at >= t.at && len <= t.len && at - t.at <= t.len - len; }

/* One cmap subtable stb may pick: the parts its lookup reads lie in the cmap table, and every glyph it gives is
   one of the font's (stb reads the metrics of any number it gets); format 4's search values are the ones the
   specification gives, as stb's binary search walks by them. */
bool CmapOk(const Font& f, const Table& cmap, size_t at, unsigned glyphs) {
    if (!Inside(cmap, at, 4)) return false;
    switch (f.u16(at)) {
    case 0: {
        const size_t len = f.u16(at + 2);
        if (len < 6 || !Inside(cmap, at, len)) return false;
        for (size_t i = 6; i < len; i++)
            if (f.d[at + i] >= glyphs) return false;
        return true;
    }
    case 2: return true;   /* stb does not read it (no glyph) */
    case 6: {
        const size_t count = Inside(cmap, at, 10) ? f.u16(at + 8) : 0;
        if (!Inside(cmap, at, 10 + count * 2)) return false;
        for (size_t i = 0; i < count; i++)
            if (f.u16(at + 10 + i * 2) >= glyphs) return false;
        return true;
    }
    case 12:
    case 13: {
        const size_t groups = Inside(cmap, at, 16) ? f.u32(at + 12) : 0;
        if (!Inside(cmap, at, 16) || !Inside(cmap, at, 16 + groups * 12)) return false;
        for (size_t i = 0; i < groups; i++) {
            const size_t g = at + 16 + i * 12;
            const uint64_t first = f.u32(g), last = f.u32(g + 4), glyph = f.u32(g + 8);
            if (last < first || glyph + (f.u16(at) == 12 ? last - first : 0) >= glyphs) return false;
        }
        return true;
    }
    case 4: {
        if (!Inside(cmap, at, 14)) return false;
        const unsigned seg = f.u16(at + 6) / 2;
        if (!seg || !Inside(cmap, at, 16 + size_t(seg) * 8)) return false;
        unsigned range = 1, select = 0;
        while (range * 2 <= seg) range *= 2, select++;
        if (f.u16(at + 8) != range * 2 || f.u16(at + 10) != select || f.u16(at + 12) != seg * 2 - range * 2) return false;
        const size_t ends = at + 14, starts = ends + seg * 2 + 2, offsets = starts + seg * 4;
        for (unsigned i = 0, after = 0; i < seg; i++) {
            const unsigned end = f.u16(ends + i * 2), start = f.u16(starts + i * 2), off = f.u16(offsets + i * 2);
            if (start > end || start < after) return false;   /* in order, as the search needs; so all is one pass */
            after = end + 1;
            if (off && (off & 1 || !Inside(cmap, offsets + i * 2 + off, size_t(end - start + 1) * 2))) return false;
            const unsigned delta = f.u16(starts + seg * 2 + i * 2);
            for (unsigned c = start; c <= end; c++) {   /* stb: the array's value as it is, or the code plus delta */
                const unsigned g = off ? f.u16(offsets + i * 2 + off + (c - start) * 2) : (c + delta) & 0xFFFF;
                if (g >= glyphs && (off || c != 0xFFFF)) return false;
            }
        }
        return true;
    }
    default: return true;   /* a format stb does not know: it gives no glyph */
    }
}

/* ---- TrueType outlines ---- */

struct Glyf {
    const Font& f;
    Table loca, glyf;
    unsigned glyphs;
    bool long_loca;
    int lim;   /* the largest coordinate a glyph's box may have, either way */
    std::vector<signed char> state;   /* 0 not seen, 1 being walked, 2 good */
    std::vector<double> reach;        /* of a good glyph: how far from 0 its points may lie */

    /* the glyph's bytes [*a, *b) in the file, as stbtt__GetGlyfOffset finds them; false: outside glyf */
    bool Span(unsigned g, size_t* a, size_t* b) const {
        size_t x, y;
        if (long_loca) x = f.u32(loca.at + g * 4), y = f.u32(loca.at + g * 4 + 4);
        else x = size_t(f.u16(loca.at + g * 2)) * 2, y = size_t(f.u16(loca.at + g * 2 + 2)) * 2;
        *a = glyf.at + x, *b = glyf.at + y;
        return x <= y && y <= glyf.len;   /* stb reads a span that ends before it starts from its start, unbounded */
    }

    bool Box(size_t at) const {
        const int x0 = f.s16(at + 2), y0 = f.s16(at + 4), x1 = f.s16(at + 6), y1 = f.s16(at + 8);
        return x0 <= x1 && y0 <= y1 && x0 >= -lim && y0 >= -lim && x1 <= lim && y1 <= lim;
    }

    /* *far: how far from 0 its points lie, as stb adds up their steps in shorts */
    bool Simple(size_t at, size_t end, int contours, double* far) const {
        size_t p = at + 10 + size_t(contours) * 2;
        if (p + 2 > end) return false;
        int last = -1, before = -1;
        for (int i = 0; i < contours; i++) {
            const int e = f.u16(at + 10 + size_t(i) * 2);
            if (e <= last) return false;   /* the specification's order; stb counts contours by it */
            before = last, last = e;
        }
        const size_t points = size_t(last) + 1;
        p += 2 + f.u16(p);   /* the instructions */
        size_t xs = 0, ys = 0;
        unsigned char fl = 0;
        std::vector<unsigned char> flags(points);
        for (size_t i = 0; i < points;) {
            if (p >= end) return false;
            fl = f.d[p++];
            size_t repeat = 1;
            if (fl & 8) {
                if (p >= end) return false;
                repeat += f.d[p++];
            }
            if (repeat > points - i) repeat = points - i;   /* stb's flag loop stops at the count */
            xs += repeat * (fl & 2 ? 1 : fl & 16 ? 0 : 2);
            ys += repeat * (fl & 4 ? 1 : fl & 32 ? 0 : 2);
            for (size_t k = 0; k < repeat; k++) flags[i + k] = fl;
            i += repeat;
        }
        /* a last contour of one point off the curve: stb looks at the point after it, past its array */
        if (last == before + 1 && !(fl & 1)) return false;
        if (p + xs + ys > end) return false;
        *far = 0;
        for (int axis = 0; axis < 2; axis++) {
            const unsigned one = axis ? 4 : 2, same = axis ? 32 : 16;
            int16_t v = 0;
            for (size_t i = 0; i < points; i++) {
                if (flags[i] & one) v = int16_t(v + (flags[i] & same ? f.d[p] : -f.d[p])), p++;
                else if (!(flags[i] & same)) v = int16_t(v + f.s16(p)), p += 2;
                *far = std::fmax(*far, std::fabs(double(v)));
            }
        }
        return true;
    }

    /* g and every glyph it is made of; a composite deeper than 8 or naming itself is refused */
    bool Ok(unsigned g, int depth) {
        if (g >= glyphs) return false;
        if (state[g] == 2) return true;
        if (state[g] == 1 || depth > 8) return false;
        size_t a, b;
        if (!Span(g, &a, &b)) return false;
        if (a >= b) return state[g] = 2, true;
        if (b - a < 10 || !Box(a)) return false;
        state[g] = 1;
        const int contours = f.s16(a);
        bool ok = true;
        reach[g] = 0;
        if (contours >= 0) {
            ok = !contours || Simple(a, b, contours, &reach[g]);   /* stb draws no contour of a glyph without them */
        } else {
            /* stb moves a part's points by m * (matrix * point + offset) into shorts: they must stay shorts */
            double far = 0;
            size_t p = a + 10;
            for (unsigned more = 1; ok && more;) {
                if (p + 4 > b) { ok = false; break; }
                const unsigned fl = f.u16(p), part = f.u16(p + 2);
                const size_t q = p + 4 + (fl & 1 ? 4 : 2);
                p = q + (fl & 8 ? 2 : fl & 64 ? 4 : fl & 128 ? 8 : 0);
                ok = p <= b && Ok(part, depth + 1);
                if (!ok) break;
                const double dx = fl & 1 ? f.s16(q - 4) : (signed char)f.d[q - 2], dy = fl & 1 ? f.s16(q - 2) : (signed char)f.d[q - 1];
                double m[4] = {1, 0, 0, 1};
                if (fl & 8) m[0] = m[3] = f.s16(q) / 16384.0;
                else if (fl & 64) m[0] = f.s16(q) / 16384.0, m[3] = f.s16(q + 2) / 16384.0;
                else if (fl & 128) for (int k = 0; k < 4; k++) m[k] = f.s16(q + 2 * k) / 16384.0;
                const double sx = std::sqrt(m[0] * m[0] + m[1] * m[1]), sy = std::sqrt(m[2] * m[2] + m[3] * m[3]);
                const double r = reach[part];
                far = std::fmax(far, std::fmax(sx * ((std::fabs(m[0]) + std::fabs(m[2])) * r + std::fabs(dx)),
                                               sy * ((std::fabs(m[1]) + std::fabs(m[3])) * r + std::fabs(dy))));
                more = fl & 32;
            }
            ok = ok && far <= 32767;
            reach[g] = far;
        }
        state[g] = ok ? 2 : 0;
        return ok;
    }
};

/* ---- CFF outlines: stb reads them through its bounded buffers, but those are as long as stb believes the table
   to be, so each INDEX and DICT it opens must lie inside the real table. ---- */

struct Cff {
    const Font& f;
    Table t;

    /* An INDEX at `at`: its end (the next byte) in *end; the data of item i is [Item(i), Item(i+1)) */
    bool Index(size_t at, size_t* end, unsigned* count, size_t* offsets, unsigned* size) const {
        if (!Inside(t, at, 2)) return false;
        *count = f.u16(at);
        if (!*count) return *end = at + 2, *offsets = at + 2, *size = 1, true;
        if (!Inside(t, at, 3)) return false;
        *size = f.d[at + 2];
        *offsets = at + 3;
        if (*size < 1 || *size > 4 || !Inside(t, *offsets, size_t(*count + 1) * *size)) return false;
        size_t prev = 1;
        for (unsigned i = 0; i <= *count; i++) {
            const size_t o = Off(*offsets, *size, i);
            if (o < prev) return false;
            prev = o;
        }
        const size_t data = *offsets + size_t(*count + 1) * *size - 1;
        if (!Inside(t, data, prev)) return false;
        *end = data + prev;
        return true;
    }
    size_t Off(size_t offsets, unsigned size, unsigned i) const {
        size_t o = 0;
        for (unsigned k = 0; k < size; k++) o = o << 8 | f.d[offsets + size_t(i) * size + k];
        return o;
    }

    /* The integer operands of a DICT's operator (12 x as 0x100 | x), as stbtt__dict_get_ints reads them */
    bool Dict(size_t a, size_t b, unsigned op, long* out, int want) const {
        long v[48];
        int n = 0;
        for (size_t p = a; p < b;) {
            const unsigned c = f.d[p];
            if (c >= 28 && c != 31 && c != 255) {
                long x = 0;
                if (c == 30) {   /* a real: its nibbles, to the 0xF */
                    for (p++; p < b && (f.d[p] & 0x0F) != 0x0F && (f.d[p] >> 4) != 0x0F; p++) {}
                    p++;
                } else if (c == 28) {
                    if (p + 3 > b) return false;
                    x = int16_t(f.d[p + 1] << 8 | f.d[p + 2]), p += 3;
                } else if (c == 29) {
                    if (p + 5 > b) return false;
                    x = int32_t(uint32_t(f.d[p + 1]) << 24 | uint32_t(f.d[p + 2]) << 16 | uint32_t(f.d[p + 3]) << 8 | f.d[p + 4]), p += 5;
                } else if (c <= 246) {
                    x = long(c) - 139, p += 1;
                } else {
                    if (p + 2 > b) return false;
                    x = c <= 250 ? (long(c) - 247) * 256 + f.d[p + 1] + 108 : -(long(c) - 251) * 256 - f.d[p + 1] - 108, p += 2;
                }
                if (n < 48) v[n++] = x;
                continue;
            }
            unsigned o = c;
            if (c == 12) {
                if (p + 2 > b) return false;
                o = 0x100 | f.d[p + 1], p++;
            }
            p++;
            if (o == op) {
                for (int i = 0; i < want; i++) out[i] = i < n ? v[i] : 0;
                return true;
            }
            n = 0;
        }
        return true;   /* not there: out keeps what it had */
    }

    /* A Private DICT named by `top` [a, b) and its local Subrs */
    bool Private(size_t a, size_t b) const {
        long p[2] = {0, 0};
        if (!Dict(a, b, 18, p, 2)) return false;
        if (!p[0] && !p[1]) return true;
        if (p[0] < 0 || p[1] < 0 || !Inside(t, t.at + size_t(p[1]), size_t(p[0]))) return false;
        long subrs = 0;
        const size_t pa = t.at + size_t(p[1]), pb = pa + size_t(p[0]);
        if (!Dict(pa, pb, 19, &subrs, 1)) return false;
        if (!subrs) return true;
        size_t end, offs;
        unsigned count, size;
        return subrs > 0 && Index(pa + size_t(subrs), &end, &count, &offs, &size);
    }

    bool Ok(unsigned glyphs) const {
        if (!Inside(t, t.at, 4)) return false;
        size_t at = t.at + f.d[t.at + 2], end, offs[4], top_a = 0, top_b = 0;
        unsigned count[4], size[4];
        for (int i = 0; i < 4; i++) {   /* name, top DICT, string, global Subrs */
            if (!Index(at, &end, &count[i], &offs[i], &size[i])) return false;
            if (i == 1) {
                if (!count[1]) return false;
                const size_t base = offs[1] + size_t(count[1] + 1) * size[1] - 1;
                top_a = base + Off(offs[1], size[1], 0), top_b = base + Off(offs[1], size[1], 1);
            }
            at = end;
        }
        long charstrings = 0, fdarray = 0, fdselect = 0;
        if (!Dict(top_a, top_b, 17, &charstrings, 1) || !Dict(top_a, top_b, 0x100 | 36, &fdarray, 1) ||
            !Dict(top_a, top_b, 0x100 | 37, &fdselect, 1) || !Private(top_a, top_b))
            return false;
        if (charstrings <= 0 || !Index(t.at + size_t(charstrings), &end, &count[0], &offs[0], &size[0]) || count[0] < glyphs)
            return false;
        if (!fdarray) return true;
        if (fdarray < 0 || fdselect <= 0 || !Index(t.at + size_t(fdarray), &end, &count[1], &offs[1], &size[1])) return false;
        const size_t base = offs[1] + size_t(count[1] + 1) * size[1] - 1;
        for (unsigned i = 0; i < count[1]; i++)
            if (!Private(base + Off(offs[1], size[1], i), base + Off(offs[1], size[1], i + 1))) return false;
        const size_t s = t.at + size_t(fdselect);   /* stb reads format 0 (a byte a glyph) and 3 (ranges) */
        if (!Inside(t, s, 1)) return false;
        if (f.d[s] == 0) return Inside(t, s, 1 + size_t(glyphs));
        if (f.d[s] == 3) return Inside(t, s, 3) && Inside(t, s, 5 + size_t(f.u16(s + 1)) * 3);
        return true;
    }
};

}  // namespace

bool xsg_font_usable(const unsigned char* d, size_t n) {
    static const unsigned char kTags[][4] = {{0, 1, 0, 0}, {'O', 'T', 'T', 'O'}, {'t', 'r', 'u', 'e'}};
    if (n < 12 || n > 0x7FFFFFFF) return false;
    bool tag = false;
    for (const auto& t : kTags) tag = tag || !std::memcmp(d, t, 4);
    const Font f{d, n};
    if (!tag || 12 + size_t(f.u16(4)) * 16 > n) return false;
    for (unsigned i = 0; i < f.u16(4); i++) {
        const size_t rec = 12 + size_t(i) * 16, at = f.u32(rec + 8), len = f.u32(rec + 12);
        if (at > n || len > n - at) return false;
    }
    const Table cmap = Find(f, "cmap"), head = Find(f, "head"), hhea = Find(f, "hhea"), hmtx = Find(f, "hmtx"),
                maxp = Find(f, "maxp"), loca = Find(f, "loca"), glyf = Find(f, "glyf"), cff = Find(f, "CFF ");
    if (!cmap.found || !head.found || !hhea.found || !hmtx.found || !maxp.found) return false;
    if (head.len < 54 || hhea.len < 36 || maxp.len < 6 || cmap.len < 4) return false;
    const unsigned em = f.u16(head.at + 18), glyphs = f.u16(maxp.at + 4), metrics = f.u16(hhea.at + 34);
    const int ascent = f.s16(hhea.at + 4), descent = f.s16(hhea.at + 6);
    /* ImGui scales by ascent - descent: a font whose letters are far taller than that would not fit the atlas */
    if (em < 16 || em > 16384 || !glyphs || !metrics || metrics > glyphs || ascent - descent < int(em) / 2) return false;
    if (size_t(metrics) * 4 + size_t(glyphs - metrics) * 2 > hmtx.len) return false;
    const unsigned subtables = f.u16(cmap.at + 2);
    if (!Inside(cmap, cmap.at, 4 + size_t(subtables) * 8)) return false;
    bool mapped = false;
    for (unsigned i = 0; i < subtables; i++) {
        const size_t rec = cmap.at + 4 + size_t(i) * 8;
        const unsigned platform = f.u16(rec), encoding = f.u16(rec + 2);
        if (platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10))) {
            if (!CmapOk(f, cmap, cmap.at + f.u32(rec + 4), glyphs)) return false;
            mapped = true;
        }
    }
    if (!mapped) return false;
    const int lim = em * 16 < 32767 ? int(em) * 16 : 32767;   /* real fonts reach 12 em (Arabic); more cannot be packed */
    if (!glyf.found) {   /* stb reads CFF outlines only when there is no glyf */
        Cff c{f, cff};
        return cff.found && c.Ok(glyphs);
    }
    const unsigned format = f.u16(head.at + 50);
    if (!loca.found || !glyf.found || format > 1 || loca.len < size_t(glyphs + 1) * (format ? 4 : 2)) return false;
    Glyf g{f, loca, glyf, glyphs, format == 1, lim, std::vector<signed char>(glyphs, 0), std::vector<double>(glyphs, 0)};
    for (unsigned i = 0; i < glyphs; i++)
        if (!g.Ok(i, 0)) return false;
    return true;
}
