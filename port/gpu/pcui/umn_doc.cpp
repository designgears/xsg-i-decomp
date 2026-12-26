/* The native PC UI: the U.M.N.'s texts and pictures.  See umn_doc.h. */
#include "umn_doc.h"

#include "../menu/menu_render.h"
#include "pcui.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_image.h"
#pragma GCC diagnostic pop

namespace pcui {
namespace {

/* ------------------------------------------------------------- pictures */
uint64_t g_tex[PM_UMN_IMAGES];      // kept and refilled: a texture cannot be given back, only made small
bool g_full[PM_UMN_IMAGES];
uint32_t g_serial;

/* ------------------------------------------------------------- characters */
struct Ch { unsigned u; ImU32 col; int at; };

unsigned Next(const char** s) {
    const auto* p = reinterpret_cast<const unsigned char*>(*s);
    if (p[0] < 0x80) { *s += 1; return p[0]; }
    if (p[0] < 0xe0 && p[1]) { *s += 2; return unsigned(p[0] & 31) << 6 | (p[1] & 63); }
    if (p[1] && p[2]) { *s += 3; return unsigned(p[0] & 15) << 12 | unsigned(p[1] & 63) << 6 | (p[2] & 63); }
    *s += 1;
    return '?';
}
void Put(std::string& s, unsigned u) {
    if (u < 0x80) s += char(u);
    else if (u < 0x800) s += char(0xc0 | u >> 6), s += char(0x80 | (u & 63));
    else s += char(0xe0 | u >> 12), s += char(0x80 | (u >> 6 & 63)), s += char(0x80 | (u & 63));
}

/* The PS2's colours, for this ground: its greys become the UI's own, the others keep their hue. */
ImU32 Tone(uint32_t rgb) {
    const int r = int(rgb >> 16) & 255, g = int(rgb >> 8) & 255, b = int(rgb) & 255;
    const int hi = std::max({r, g, b}), lo = std::min({r, g, b});
    if (hi - lo >= 48) return Mix(IM_COL32(r, g, b, 255), c::kText, 0.22f);
    const float v = float(hi) / 255;
    if (v > 0.9f) return c::kText;
    return v > 0.4f ? Mix(c::kText3, c::kText, (v - 0.4f) * 1.8f) : Fade(c::kText3, 0.3f + v);
}

/* Characters with their colours, `spans` read along the way */
std::vector<Ch> Read(const char* s, const PmUmnSpan* span, int spans, int base) {
    std::vector<Ch> v;
    ImU32 col = c::kText;
    int k = 0;
    while (k < spans && span[k].at < base) ++k;
    for (const char* p = s; *p;) {
        const int at = int(p - s);
        while (k < spans && span[k].at <= base + at) col = Tone(span[k++].rgb);
        v.push_back({Next(&p), col, at});
    }
    return v;
}

/* ------------------------------------------------------------- shapes */
/* The arms of a frame's character: left, right, up, down; 0 none, 1 light, 2 heavy */
struct Frame { unsigned short u; char arm[5]; };
constexpr Frame kFrame[] = {
    {0x2500, "1100"}, {0x2501, "2200"}, {0x2502, "0011"}, {0x2503, "0022"}, {0x250c, "0101"}, {0x250f, "0202"}, {0x2510, "1001"},
    {0x2513, "2002"}, {0x2514, "0110"}, {0x2517, "0220"}, {0x2518, "1010"}, {0x251b, "2020"}, {0x251c, "0111"}, {0x251d, "0211"},
    {0x2520, "0122"}, {0x2523, "0222"}, {0x2524, "1011"}, {0x2525, "2011"}, {0x2528, "1022"}, {0x252b, "2022"}, {0x252c, "1101"},
    {0x252f, "2201"}, {0x2530, "1102"}, {0x2533, "2202"}, {0x2534, "1110"}, {0x2537, "2210"}, {0x2538, "1120"}, {0x253b, "2220"},
    {0x253c, "1111"}, {0x253f, "2211"}, {0x2542, "1122"}, {0x254b, "2222"},
};
const char* Arms(unsigned u) {
    for (const Frame& f : kFrame) if (f.u == u) return f.arm;
    return nullptr;
}
bool Bullet(unsigned u) {
    switch (u) {
    case 0x25a0: case 0x25a1: case 0x25b2: case 0x25b3: case 0x25bc: case 0x25bd: case 0x25c6: case 0x25cb: case 0x25cf:
    case 0x2605: case 0x203b: case 0x2015: case 0xb7: case 0x2190: case 0x2191: case 0x2192: case 0x2193: return true;
    default: return false;
    }
}
bool Shape(unsigned u) { return Bullet(u) || (u >= 0x2500 && u < 0x2580); }
bool Level(unsigned u) { return u == 0x2500 || u == 0x2501 || u == 0x2015; }    // a rule: any number in a row is one line
bool Border(unsigned u) { return u >= 0x2502 && u < 0x2580 && !Level(u); }
int Cells(unsigned u) {
    if (u == PM_UMN_CIPHER || u == 0x2122 || u == 0x178 || u == 0x152 || u == 0x153) return 1;
    return u < 0x100 && u != 0xb7 ? 1 : 2;
}

/* A diamond (4 points) or a star (10), in one piece: two triangles would show their seam */
void Pointed(float cx, float cy, float r, int n, ImU32 col) {
    ImVec2 p[10];
    for (int i = 0; i < n; ++i) {
        const float a = float(i) * 6.2831853f / float(n) - 1.57079633f, k = n == 10 && i & 1 ? r * 0.42f : r;
        p[i] = {(cx + std::cos(a) * k) * ui.s, (cy + std::sin(a) * k) * ui.s};
    }
    ui.dl->AddConcavePolyFilled(p, n, Fade(col, ui.a));
}

/* One bullet, or n cells of a frame, in a box two columns wide */
void Sign(unsigned u, int n, float x, float top, float line, ImU32 col, float k) {
    const float w = kUmnCell * 2 * k, cx = x + w * 0.5f, cy = top + line * 0.5f, s = 7 * k;
    if (const char* arm = Arms(u)) {
        const ImU32 ink = Mix(IM_COL32(12, 18, 31, 255), col | 0xff000000u, 0.62f);
        auto th = [](char a) { return a == '2' ? 2.6f : 1.4f; };
        const float mid = std::max(arm[2] != '0' ? th(arm[2]) : 0, arm[3] != '0' ? th(arm[3]) : 0) * 0.5f;    // the corner is closed
        const float r = x + w * float(n);
        if (arm[0] != '0') Fill({x, cy - th(arm[0]) * 0.5f, (arm[1] != '0' ? r : cx + mid) - x, th(arm[0])}, ink);
        else if (arm[1] != '0') Fill({cx - mid, cy - th(arm[1]) * 0.5f, r - cx + mid, th(arm[1])}, ink);
        if (arm[2] != '0') Fill({cx - th(arm[2]) * 0.5f, top, th(arm[2]), cy - top + 0.5f}, ink);
        if (arm[3] != '0') Fill({cx - th(arm[3]) * 0.5f, cy, th(arm[3]), top + line - cy + 0.5f}, ink);
        return;
    }
    switch (u) {
    case 0x2015: Fill({x, cy - 0.7f, w * float(n), 1.4f}, col); break;
    case 0x25a0: Fill({cx - s, cy - s, 2 * s, 2 * s}, col); break;
    case 0x25a1: Stroke({cx - s, cy - s, 2 * s, 2 * s}, col, 1.6f); break;
    case 0x25b2: Tri({cx, cy - s}, {cx + s, cy + s * 0.8f}, {cx - s, cy + s * 0.8f}, col); break;
    case 0x25bc: Tri({cx - s, cy - s * 0.8f}, {cx + s, cy - s * 0.8f}, {cx, cy + s}, col); break;
    case 0x25b3: case 0x25bd: {
        const float d = u == 0x25b3 ? 1.0f : -1.0f;
        const float base = cy + s * 0.8f * d;
        Line(cx, cy - s * d, cx + s, base, col, 1.6f);
        Line(cx - s, base, cx + s, base, col, 1.6f);
        Line(cx - s, base, cx, cy - s * d, col, 1.6f);
        break;
    }
    case 0x25c6: Pointed(cx, cy, s, 4, col); break;
    case 0x25cb: Ring(cx, cy, s, col, 1.6f); break;
    case 0x25cf: Disc(cx, cy, s * 0.8f, col); break;
    case 0xb7: Disc(cx, cy, 3, col); break;
    case 0x2605: Pointed(cx, cy, s * 1.4f, 10, col); break;
    case 0x2190: case 0x2192: {
        const float d = u == 0x2192 ? 1.0f : -1.0f;
        Line(cx - s * 1.3f, cy - 1, cx + s * 1.3f, cy - 1, col, 2);
        Tri({cx + s * 1.5f * d, cy}, {cx + s * 0.3f * d, cy - s * 0.8f}, {cx + s * 0.3f * d, cy + s * 0.8f}, col);
        break;
    }
    case 0x2191: case 0x2193: {
        const float d = u == 0x2193 ? 1.0f : -1.0f;
        Line(cx - 1, cy - s * 1.3f, cx - 1, cy + s * 1.3f, col, 2);
        Tri({cx, cy + s * 1.5f * d}, {cx - s * 0.8f, cy + s * 0.3f * d}, {cx + s * 0.8f, cy + s * 0.3f * d}, col);
        break;
    }
    case 0x203b:
        Line(cx - s * 0.8f, cy - s * 0.8f, cx + s * 0.8f, cy + s * 0.8f, col, 1.6f);
        Line(cx + s * 0.8f, cy - s * 0.8f, cx - s * 0.8f, cy + s * 0.8f, col, 1.6f);
        for (int i = 0; i < 4; ++i) Disc(cx + (i == 0 ? -s : i == 1 ? s : 0), cy + (i == 2 ? -s : i == 3 ? s : 0), 1.6f, col);
        break;
    default: break;
    }
}

/* ------------------------------------------------------------- setting */
struct Tok {
    int from, to;              // columns
    unsigned sym;              // 0: words
    int n;
    ImU32 col;
    std::vector<Sheet::Piece> words;    // x from the first
    float w, x;
    size_t a, b;               // the characters
};

void Words(Tok& t, const std::vector<Ch>& ch, size_t a, size_t b, Type type) {
    for (size_t i = a; i < b;) {
        Sheet::Piece p{t.w, 0, ch[i].col, ch[i].u == PM_UMN_CIPHER ? unsigned(PM_UMN_CIPHER) : 0u, 0, {}};
        size_t j = i;
        for (; j < b && ch[j].col == ch[i].col && (ch[j].u == PM_UMN_CIPHER) == (p.sym != 0); ++j)
            if (p.sym) p.n++;
            else Put(p.s, ch[j].u);
        t.w += p.sym ? float(p.n) * kUmnCell : TextW(type, p.s.c_str());
        t.words.push_back(std::move(p));
        i = j;
    }
}

}  // namespace

Sheet SetColumns(const PmUmnDoc& d) {
    const TextScale one(1);    // set at the type's own size: SheetScale grows it ([display] text_size), not the menus' size too
    Sheet s;
    s.type = kRow;
    s.line = kUmnLine;
    s.w = 47.4f * kUmnCell;
    const std::vector<Ch> ch = Read(d.text, d.span, d.spans, 0);
    std::vector<std::vector<Tok>> line(1);
    std::vector<size_t> starts{0};
    for (size_t i = 0; i < ch.size(); ++i)
        if (ch[i].u == '\n') starts.push_back(i + 1);
    line.resize(starts.size());
    int mark = 0;
    for (size_t l = 0; l < starts.size(); ++l) {
        const size_t end = l + 1 < starts.size() ? starts[l + 1] - 1 : ch.size();
        const int last = end < ch.size() ? ch[end].at : int(std::strlen(d.text));
        for (; mark < d.marks && mark < PM_UMN_MARKS && d.mark[mark] <= last; ++mark) s.mark.push_back(float(l) * s.line);
        int col = 0;
        for (size_t i = starts[l]; i < end;) {
            const unsigned u = ch[i].u;
            if (u == ' ') { ++col, ++i; continue; }
            Tok t{col, col, 0, 1, ch[i].col, {}, 0, 0, i, i};
            if (Shape(u)) {
                t.sym = u;
                for (++i; Level(u) && i < end && ch[i].u == u && ch[i].col == t.col; ++i) t.n++;
                col += 2 * t.n;
            } else {
                size_t j = i;                  // up to a gap of two columns, or a shape
                while (j < end && !Shape(ch[j].u) && !(ch[j].u == ' ' && (j + 1 >= end || ch[j + 1].u == ' ' || Shape(ch[j + 1].u))))
                    col += Cells(ch[j++].u);
                Words(t, ch, i, j, s.type);
                t.b = i = j;
            }
            t.to = col;
            line[l].push_back(std::move(t));
        }
    }

    // where each run of words goes: at its column, unless the spaces around it were there to centre it
    auto lone = [&](size_t l) { return line[l].size() == 1 && !line[l][0].sym; };
    std::vector<float> at(line.size(), -1);    // of a lone run
    for (size_t l = 0; l < line.size();) {
        if (!lone(l)) { ++l; continue; }
        size_t e = l;
        float lo = 1e9f, hi = 0, sum = 0;
        int first = 1 << 20, most = 0, right = 0;
        for (; e < line.size() && lone(e); ++e) {
            const Tok& t = line[e][0];
            const float mid = float(t.from + t.to) * 0.5f;
            lo = std::min(lo, mid), hi = std::max(hi, mid), sum += mid;
            first = std::min(first, t.from), most = std::max(most, t.from), right = std::max(right, t.to);
        }
        bool pic = false;                      // beside a picture the column is the picture's edge
        for (int i = 0; i < d.images; ++i) {
            const PmUmnImage& im = d.image[i];
            pic |= float(im.y) < float(e) * 24 && float(im.y + im.h) > float(l) * 24;
        }
        const float mid = sum / float(e - l);
        const bool centred = e - l > 1 ? hi - lo <= 2 && most - first >= 2 && first >= 4 : !pic && first >= 8 && std::fabs(mid - 22) <= 2.5f;
        const bool ends = e - l == 1 && !pic && first >= 18 && right >= 40;
        for (size_t i = l; i < e; ++i) {
            const Tok& t = line[i][0];
            if (centred) at[i] = mid * kUmnCell - t.w * 0.5f;
            else if (ends) at[i] = float(right) * kUmnCell - t.w;
        }
        l = e;
    }
    // a line that starts under a word of the one before starts under that word, wherever type has put it
    auto hang = [&](size_t l) {
        const int col = line[l][0].from;
        if (l && lone(l) && at[l] < 0 && at[l - 1] < 0)
            for (const Tok& t : line[l - 1]) {
                if (t.sym || t.from > col || t.to <= col) continue;
                int c = t.from;
                size_t i = t.a;
                while (i < t.b && c < col) c += Cells(ch[i++].u);
                if (c != col || (i > t.a && ch[i - 1].u != ' ')) break;
                Tok head{0, 0, 0, 1, 0, {}, 0, 0, 0, 0};
                Words(head, ch, t.a, i, s.type);
                return t.x + head.w;
            }
        return float(col) * kUmnCell;
    };
    for (size_t l = 0; l < line.size(); ++l) {
        const float top = float(l) * s.line;
        float edge = 0;
        for (size_t k = 0; k < line[l].size(); ++k) {
            Tok& t = line[l][k];
            float x = k ? float(t.from) * kUmnCell : hang(l);
            if (t.sym) {
                s.piece.push_back({x, top, t.col, t.sym, t.n, {}});
                edge = float(t.to) * kUmnCell;
                continue;
            }
            if (at[l] >= 0) x = at[l];
            if (k && k + 1 < line[l].size() && line[l][k - 1].sym && line[l][k + 1].sym) {
                const Tok &p = line[l][k - 1], &q = line[l][k + 1];
                const int lead = t.from - p.to, trail = q.from - t.to;
                const bool box = Border(p.sym) && Border(q.sym) && (std::abs(lead - trail) <= 2 ? lead >= 2 || t.to - t.from <= 12 : lead >= 3 && trail <= lead + 4);
                if (box || (p.sym == q.sym && Bullet(p.sym) && lead == trail)) x = (float(p.to + q.from) * kUmnCell - t.w) * 0.5f;
            }
            t.x = x = std::max(x, edge);
            for (Sheet::Piece& w : t.words) {
                w.x += x;
                w.top = top;
                s.piece.push_back(std::move(w));
            }
            edge = x + t.w + 5;
        }
    }
    s.h = float(line.size()) * s.line;
    for (int i = 0; i < d.images; ++i) s.h = std::max(s.h, float(d.image[i].y + d.image[i].h) / 24 * s.line);
    return s;
}

/* A word the PS2 page divided at the end of a line, "deter-" "mined".  The hyphen stays in the few that are spelled with
   one: before a capital (anti-Gnosis), and after these. */
static bool KeepsHyphen(const std::string& before, unsigned next) {
    return (next >= 'A' && next <= 'Z') || before == "gate" || before == "near" || before == "non";
}

Sheet SetProse(const char* text, const PmUmnSpan* span, int spans, int base, float w, Type type, bool rejoin) {
    const TextScale one(1);    // as SetColumns
    Sheet s;
    s.type = type;
    s.line = LineH(type);
    s.w = w;
    std::vector<Ch> ch = Read(text, span, spans, base);
    const size_t end_of_text = ch.size();          // behind it: divided words put together again

    struct Word { size_t from, to; };
    const float space = TextW(type, " ");
    float top = 0;
    bool gap = false;                              // an empty line came before
    std::vector<Word> para;
    size_t length = 0;                             // characters in the last PS2 line
    float indent = 0;
    auto flush = [&] {
        float x = indent;
        bool fresh = true;
        for (const Word& k : para) {
            std::vector<Sheet::Piece> part;        // a word, whatever its colours
            float ww = 0;
            for (size_t i = k.from; i < k.to;) {
                Sheet::Piece p{ww, 0, ch[i].col, 0, 0, {}};
                size_t e = i;
                for (; e < k.to && ch[e].col == ch[i].col; ++e) Put(p.s, Shape(ch[e].u) || ch[e].u == PM_UMN_CIPHER ? '*' : ch[e].u);
                ww += TextW(type, p.s.c_str());
                part.push_back(std::move(p));
                i = e;
            }
            if (!fresh && x + space + ww > w) top += s.line, x = indent, fresh = true;
            if (!fresh) x += space;
            for (size_t i = 0; i < part.size(); ++i) {
                Sheet::Piece& p = part[i];
                if (i == 0 && !fresh && s.piece.back().col == p.col) {     // words of one colour are one string: kerned and drawn once
                    s.piece.back().s += " " + p.s;
                    continue;
                }
                p.x += x;
                p.top = top;
                s.piece.push_back(std::move(p));
            }
            x += ww;
            fresh = false;
        }
        if (!para.empty()) top += s.line;
        para.clear();
    };
    for (size_t i = 0; i <= end_of_text;) {
        size_t end = i;
        while (end < end_of_text && ch[end].u != '\n') ++end;
        std::vector<Word> words;
        size_t lead = 0;
        for (size_t k = i; k < end;) {
            if (ch[k].u == ' ') { lead += words.empty(); ++k; continue; }
            size_t e = k;
            while (e < end && ch[e].u != ' ') ++e;
            words.push_back({k, e});
            k = e;
        }
        if (words.empty()) {
            flush();
            gap = !s.piece.empty();
        } else {
            // a line goes on in the next one when its first word would not have fitted: the PS2 page held 53 characters or more
            const bool on = !para.empty() && (rejoin || length + 1 + words[0].to - words[0].from >= 53);
            if (!on) {
                flush();
                if (gap) top += s.line * 0.6f;
                gap = false;
                indent = lead > 1 ? float(lead - 1) * 12 : 0;      // one space is the page's margin
            }
            length = words.back().to - i;
            auto letter = [&](size_t k) { return (ch[k].u | 32) >= 'a' && (ch[k].u | 32) <= 'z'; };
            if (on && para.back().to - para.back().from > 1 && ch[para.back().to - 1].u == '-' && letter(para.back().to - 2) &&
                letter(words[0].from)) {
                const Word a = para.back(), b = words[0];
                std::string before;
                for (size_t k = a.from; k + 1 < a.to; ++k) before += char(ch[k].u < 128 ? ch[k].u : '?');
                const size_t from = ch.size(), keep = KeepsHyphen(before, ch[b.from].u) ? 0 : 1;
                for (size_t k = a.from; k < a.to - keep; ++k) ch.push_back(Ch(ch[k]));
                for (size_t k = b.from; k < b.to; ++k) ch.push_back(Ch(ch[k]));
                para.back() = {from, ch.size()};
                words.erase(words.begin());
            }
            para.insert(para.end(), words.begin(), words.end());
        }
        i = end + 1;
    }
    flush();
    s.h = top;
    return s;
}

void SheetScale(Sheet& s, float k) {
    for (Sheet::Piece& p : s.piece) p.x *= k, p.top *= k;
    for (float& m : s.mark) m *= k;
    s.w *= k, s.h *= k, s.line *= k, s.k *= k;
}

void SheetDraw(const Sheet& s, float x, float y, const R& clip, float dim) {
    for (size_t k = 0; k < s.piece.size(); ++k) {
        const Sheet::Piece& p = s.piece[k];
        const float top = y + p.top, mid = top + s.line * 0.5f;
        if (top + s.line < clip.y || top > clip.b()) continue;
        const ImU32 col = dim > 0 ? Fade(p.col, 1 - dim) : p.col;
        if (!p.sym) { TextAt(s.type, s.k, x + p.x, mid, col, p.s.c_str()); continue; }
        if (p.sym != PM_UMN_CIPHER) { Sign(p.sym, p.n, x + p.x, top, s.line, col, s.k); continue; }
        for (int i = 0; i < p.n; ++i) {            // each at its own moment, about once a second
            static const char kSet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ0123456789";
            const uint64_t own = Key("cipher", int(k), i);
            const uint64_t now = Key("cipher", int(own & 0xffff), int(ui.t * 0.9 + double(own >> 16 & 1023) / 1024));
            const char one[2] = {kSet[now % (sizeof kSet - 1)], 0};
            TextAt(kLabel, s.k, x + p.x + (float(i) + 0.5f) * kUmnCell * s.k, mid, Fade(col, 0.7f), one, kC);
        }
    }
}

uint64_t UmnPicture(int32_t serial, int i) {
    return i >= 0 && i < PM_UMN_IMAGES && g_full[i] && g_serial == uint32_t(serial) ? g_tex[i] : 0;
}

void UmnPictures(uint32_t serial, uint32_t files, const uint8_t* p, uint32_t len) {
    g_serial = serial;
    size_t at = size_t(files) * 4;
    for (uint32_t i = 0; i < PM_UMN_IMAGES; ++i) {
        uint32_t size = 0;
        int w = 0, h = 0, n = 0;
        unsigned char* px = nullptr;
        if (i < files && size_t(i + 1) * 4 <= len) std::memcpy(&size, p + size_t(i) * 4, 4);
        // A mod's .uml can claim any size in a few bytes: the disc's are a few hundred texels a side
        if (size && at + size <= len && stbi_info_from_memory(p + at, int(size), &w, &h, &n) && w <= 4096 && h <= 4096)
            px = stbi_load_from_memory(p + at, int(size), &w, &h, &n, 4);
        if (px) {
            g_tex[i] = xsgmenu::RenderTexture(g_tex[i], reinterpret_cast<const uint32_t*>(px), uint32_t(w), uint32_t(h));
        } else if (g_full[i]) {
            const uint32_t none = 0;
            xsgmenu::RenderTexture(g_tex[i], &none, 1, 1);
        }
        g_full[i] = px != nullptr;
        stbi_image_free(px);
        at += (size_t(size) + 3) & ~size_t(3);
    }
}

}  // namespace pcui
