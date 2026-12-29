/* The native PC UI's drawing, type, motion and widgets.  See ui.h. */
#include "ui.h"

#include "../menu/cfg.h"
#include "../picture_shape.h"
#include "../ui/prompts.h"
#include "../xsg_input.h"
#include "aloud.h"
#include "clear.h"
#include "icons.h"
#include "link.h"
#include "menu_keys.h"
#include "pm.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace pcui {
namespace {

const unsigned char kBarlow[] = {
#include "Barlow-Medium.ttf.inc"
};
const unsigned char kBarlowSb[] = {
#include "Barlow-SemiBold.ttf.inc"
};
const unsigned char kCond[] = {
#include "BarlowCondensed-Medium.ttf.inc"
};
const unsigned char kCondSb[] = {
#include "BarlowCondensed-SemiBold.ttf.inc"
};
const unsigned char kGreek[] = {
#include "greek.ttf.inc"
};
const unsigned char kIcons[] = {
#include "icons.ttf.inc"
};

struct Face { const unsigned char* data; int size; float units; };
const Face kFaces[kTypes] = {
    {kCondSb, int(sizeof kCondSb), 21}, {kCond, int(sizeof kCond), 25},     {kBarlow, int(sizeof kBarlow), 25},
    {kBarlow, int(sizeof kBarlow), 28}, {kBarlowSb, int(sizeof kBarlowSb), 28}, {kCondSb, int(sizeof kCondSb), 31},
    {kCondSb, int(sizeof kCondSb), 40}, {kCondSb, int(sizeof kCondSb), 64}, {kBarlow, int(sizeof kBarlow), 38},
};
const float kIconUnits[kIcoSizes] = {26, 38, 72};

ImFont* g_font[kTypes];
ImFont* g_icon[kIcoSizes];
float g_cap[kTypes];     // the capitals' centre below the text origin, units

struct Motion { float v; double used; };
std::unordered_map<uint64_t, Motion> g_motion;
struct Born { double at, asked; };
std::unordered_map<uint64_t, Born> g_born;
/* Where a focus slab is and was: what it left fades, and it catches the light as it lands. */
struct Lit_ { R r, old; double since = -10, left = -10; unsigned frame = 0; };
Lit_ g_lit[6];
unsigned g_frame;
double g_ok = -10;      // the last press of OK, or click
double g_last_t;
double g_settled = -1;  // what came in before this (ui.t) is there at once (Resumed)
bool g_resumed;
float g_fb = 1;         // the fonts are rasterised for the framebuffer
float g_k = 1;          // TextAt's size
bool g_sized;           // g_k is a size of its own (TextAt, TextScale): [display] text_size is in it or not for it
bool g_exact;           // a key's print: as large as its cap asks, nothing added (KeyCap)
bool g_list_text;       // a list's rows are drawing (ListText): a long line is cut, not drawn smaller
float g_read = 1;       // [display] text_size for the menus' type, as far as the page has room for it (TextRoom)
struct { int t = -1; float k = 0; } g_fit;   // a line drawn smaller to fit its room (Text's maxw)
/* How much of text_size each face takes: all of it what is read, less the larger a face is already; what people say has
   its own (hud.h TextK) */
const float kReadShare[kTypes] = {1, 1, 1, 1, 1, 0.75f, 0.5f, 0.25f, 0};
/* The smallest type, pixels: its capitals (0.7 of it in Barlow) 12 high, its small letters 9.  Only below 900 lines (the
   Steam Deck's 800) is a face smaller than that. */
constexpr float kLeastPx = 17.5f;
}  // namespace
float Least(Type t) { return kLeastPx / (kFaces[t].units * ui.s); }
namespace {
/* The size t is drawn at, times its own */
float TypeK(Type t) {
    if (g_exact) return g_k;
    if (g_fit.t == int(t)) return g_fit.k;
    return std::max(g_sized ? g_k : 1 + (g_read - 1) * kReadShare[t], Least(t));
}
}  // namespace
float Step(Type a, Type b, float step) {
    return step * (kFaces[a].units * TypeK(a) + kFaces[b].units * TypeK(b)) / (kFaces[a].units + kFaces[b].units);
}
namespace {

struct HintItem { int btn; std::string label; };
std::vector<HintItem> g_hints;
struct {
    std::string msg;
    double t = -100;
    bool bad = false;
} g_toast;

float Px(float v) { return v * ui.s; }
float Snap(float v) { return std::floor(v * ui.s * g_fb + 0.5f) / g_fb; }   // a unit coordinate on a pixel edge
ImVec2 P(float x, float y) { return {Snap(x), Snap(y)}; }
ImU32 A(ImU32 col) { return ui.a >= 1 ? col : Fade(col, ui.a); }

/* One UTF-8 character; `*s` moves past it. */
unsigned Decode(const char** s) {
    const unsigned char* p = reinterpret_cast<const unsigned char*>(*s);
    if (p[0] < 0x80) { *s += 1; return p[0]; }
    if ((p[0] & 0xe0) == 0xc0 && p[1]) { *s += 2; return unsigned(p[0] & 31) << 6 | (p[1] & 63); }
    if ((p[0] & 0xf0) == 0xe0 && p[1] && p[2]) { *s += 3; return unsigned(p[0] & 15) << 12 | unsigned(p[1] & 63) << 6 | (p[2] & 63); }
    *s += 1;
    return '?';
}
bool IsGlyph(unsigned u) { return u >= PM_GLYPH_CIRCLE && u <= PM_GLYPH_LAST; }
/* What the text faces do not have: a PS2 button (U+E000..E03F), or an arrow (U+2190..2193, the icon font's) */
bool Special(const char* s) {
    const auto* p = reinterpret_cast<const unsigned char*>(s);
    return (p[0] == 0xEE && p[1] == 0x80) || (p[0] == 0xE2 && p[1] == 0x86 && p[2] >= 0x90 && p[2] <= 0x93);
}
bool HasGlyph(const char* s) {
    for (; *s; ++s)
        if (Special(s)) return true;
    return false;
}

/* What draws t at g_k times its size: past 1, the same face's smallest size that is as large, else its largest (a glyph drawn
   larger than the atlas holds it is soft) */
ImFont* FontAt(Type t) {
    const float k = TypeK(t);
    if (k <= 1.02f) return g_font[t];
    const float want = kFaces[t].units * k;
    int pick = t;
    for (int i = 0; i < kTypes; ++i) {
        if (kFaces[i].data != kFaces[t].data || !g_font[i]) continue;
        const bool fits = kFaces[i].units >= want, have = kFaces[pick].units >= want;
        if (fits ? !have || kFaces[i].units < kFaces[pick].units : !have && kFaces[i].units > kFaces[pick].units) pick = i;
    }
    return g_font[pick];
}
float RawW(Type t, const char* s, const char* e = nullptr) {
    ImFont* f = FontAt(t);
    return f ? f->CalcTextSizeA(g_font[t]->FontSize * TypeK(t) / g_fb, 1e9f, 0, s, e).x / ui.s : 0;
}
/* A run without button glyphs at (x, the origin's y), both units; returns its width. */
float RawDraw(Type t, float x, float y, ImU32 col, const char* s, const char* e = nullptr) {
    ImFont* f = FontAt(t);
    if (!f) return 0;
    if (ui.dl && (col >> 24)) ui.dl->AddText(f, g_font[t]->FontSize * TypeK(t) / g_fb, P(x, y), A(col), s, e);
    return RawW(t, s, e);
}
/* An arrow as wide as it is high, for a text and for the arrow keys; way: as U+2190.. (left, up, right, down) */
void Arrow(float cx, float cy, float size, int way, ImU32 col) {
    const float dx = way == 0 ? -1.0f : way == 2 ? 1.0f : 0.0f, dy = way == 1 ? -1.0f : way == 3 ? 1.0f : 0.0f;
    const float s = Px(size) * 0.5f, x = Px(cx), y = Px(cy), th = std::max(1.0f, s * 0.36f);
    const ImVec2 tip(x + dx * s, y + dy * s), neck(x + dx * s * 0.02f, y + dy * s * 0.02f), end(x - dx * s * 0.92f, y - dy * s * 0.92f);
    ui.dl->AddLine(end, {neck.x + dx, neck.y + dy}, col, th);
    const ImVec2 a(neck.x - dy * s * 0.78f, neck.y + dx * s * 0.78f), b(neck.x + dy * s * 0.78f, neck.y - dx * s * 0.78f);
    if (dx + dy > 0 ? dy == 0 : dy != 0) ui.dl->AddTriangleFilled(a, b, tip, col);
    else ui.dl->AddTriangleFilled(b, a, tip, col);
}
/* The same with button glyphs. */
float Run(Type t, float x, float y, ImU32 col, const char* s, const char* e, bool draw) {
    if (!e) e = s + std::strlen(s);
    float at = x;
    const float h = kFaces[t].units * TypeK(t), mid = y + g_cap[t] * TypeK(t);
    for (const char* p = s; p < e;) {
        const char* q = p;
        while (q < e && !Special(q)) ++q;
        if (q > p) at += draw ? RawDraw(t, at, y, col, p, q) : RawW(t, p, q);
        if (q < e) {
            const unsigned u = Decode(&q);
            if (u >= 0x2190 && u <= 0x2193) {
                const float sz = h * 0.52f;
                if (draw) Arrow(at + sz * 0.5f + h * 0.06f, mid, sz, int(u - 0x2190), A(col));
                at += sz + h * 0.12f;
            } else if (IsGlyph(u)) at += PromptPs2(int(u), at + h * 0.05f, mid, h * 1.02f, col, draw) + h * 0.1f;
        }
        p = q;
    }
    return at - x;
}

ImVec2 CutPath(const R& r, float cut) {   // the outline of a rectangle with its bottom right corner cut, into dl's path
    const ImVec2 a = P(r.x, r.y), b = P(r.r(), r.b());
    const float k = std::min(Px(cut), std::min(b.x - a.x, b.y - a.y));
    ui.dl->PathLineTo(a);
    ui.dl->PathLineTo({b.x, a.y});
    if (k > 0) {
        ui.dl->PathLineTo({b.x, b.y - k});
        ui.dl->PathLineTo({b.x - k, b.y});
    } else {
        ui.dl->PathLineTo(b);
    }
    ui.dl->PathLineTo({a.x, b.y});
    return a;
}

}  // namespace

Ui ui;

ImU32 Mix(ImU32 a, ImU32 b, float t) {
    auto ch = [&](int s) { return ImU32(float((a >> s) & 255) * (1 - t) + float((b >> s) & 255) * t + 0.5f) << s; };
    return ch(0) | ch(8) | ch(16) | ch(24);
}

/* ------------------------------------------------------------- set-up */
void AddFonts(ImFontAtlas* atlas, float px, const ImFontConfig& base) {
    // Latin and general punctuation; Cyrillic is not in these fonts.  Alpha and beta (Neo Armor) come from another.
    static const ImWchar kText[] = {0x20, 0xFF, 0x2010, 0x2026, 0x2122, 0x2122, 0}, kGreekText[] = {0x3B1, 0x3B2, 0};
    for (int i = 0; i < kTypes; ++i) {
        ImFontConfig cfg = base;
        cfg.OversampleH = kFaces[i].units * px < 40 ? 2 : 1;
        cfg.OversampleV = 1;
        cfg.PixelSnapH = false;
        const float size = std::round(kFaces[i].units * px);
        g_font[i] = atlas->AddFontFromMemoryTTF(const_cast<unsigned char*>(kFaces[i].data), kFaces[i].size, size, &cfg, kText);
        cfg.MergeMode = true;
        atlas->AddFontFromMemoryTTF(const_cast<unsigned char*>(kGreek), int(sizeof kGreek), size, &cfg, kGreekText);
        if (const ImWchar* more = LangGlyphs())   // a language's letters past Latin-1, as far as Barlow has them
            atlas->AddFontFromMemoryTTF(const_cast<unsigned char*>(kFaces[i].data), kFaces[i].size, size, &cfg, more);
        AddModFonts(atlas, size, cfg);
    }
    for (int i = 0; i < kIcoSizes; ++i) {
        ImFontConfig cfg = base;
        cfg.OversampleH = cfg.OversampleV = 1;
        g_icon[i] = atlas->AddFontFromMemoryTTF(const_cast<unsigned char*>(kIcons), int(sizeof kIcons),
                                                std::round(kIconUnits[i] * px), &cfg, ic::kRanges);
    }
}

void Begin(ImDrawList* dl, float w, float h, float fb, double t, const Nav& nav, Device dev) {
    ui.dl = dl;
    g_fb = fb;
    ui.s = h / 1080.0f;
    ui.H = 1080;
    ui.W = w / ui.s;
    const float cw = std::min(ui.W - 112, 1800.0f);
    ui.page = {(ui.W - cw) * 0.5f, 0, cw, ui.H};
    /* The HUD at the sides of the scene drawn wide: in a window wider than that (32:9 past widescreen's 24:9, a cutscene's shape) it
       stood out in the black */
    const float pic = xsgshape::WideW() > 512 ? std::min(ui.W, 1440.0f * float(xsgshape::ShownW()) / 512.0f) : ui.W;
    ui.scene = (ui.W - pic) * 0.5f;
    ui.side = 40 + ui.scene + std::max(0.0f, (pic - 1440) * 0.5f) * float(std::clamp(xsgcfg::GetInt("display.hud_inset"), 0, 100)) / 100;   // 1440: 4:3, which every part fits
    if (t != g_last_t) AloudFrame(t);
    if (t != g_last_t) ui.dt = g_last_t > 0 ? float(std::clamp(t - g_last_t, 0.0, 0.1)) : 1 / 60.0f, ++g_frame;   // the HUD and a notice share a frame
    ui.motion = xsgcfg::GetBool("display.ui_motion");
    if (nav.hit[kOk] || nav.click) g_ok = t;
    g_last_t = ui.t = t;
    if (g_resumed) g_resumed = false, g_settled = t + 1.0;
    ui.a = 1;
    ui.nav = nav;
    ui.device = dev;
    ui.block = false;
    g_hints.clear();
    g_read = std::max(1.0f, ReadK());
    for (int i = 0; i < kTypes; ++i) {   // where a face's capitals sit in its line box
        const ImFontGlyph* g = g_font[i] ? g_font[i]->FindGlyph('H') : nullptr;
        g_cap[i] = g ? (g->Y0 + g->Y1) * 0.5f / (ui.s * g_fb) : kFaces[i].units * 0.5f;
    }
}

void End() {
    for (auto it = g_motion.begin(); it != g_motion.end();)
        it = ui.t - it->second.used > 1.0 ? g_motion.erase(it) : std::next(it);
    for (auto it = g_born.begin(); it != g_born.end();)
        it = ui.t - it->second.asked > 1.0 ? g_born.erase(it) : std::next(it);
}

/* ------------------------------------------------------------- input */
bool Over(const R& r) { return !ui.block && ui.device == kMouse && r.has(ui.nav.mouse); }
bool Clicked(const R& r) { return Over(r) && ui.nav.click; }
void Eat() {
    std::memset(ui.nav.hit, 0, sizeof ui.nav.hit);
    ui.nav.click = false;
}
void Sfx(int id) { Send(PM_CORE_SFX, id); }

/* ------------------------------------------------------------- type */
float LineH(Type t) { return kFaces[t].units * 1.16f * TypeK(t); }
float ReadK() { return float(std::clamp(xsgcfg::GetInt("display.text_size"), 80, 150)) / 100.0f; }
TextScale::TextScale(float k) : keep(g_k), sized(g_sized), fit_t(g_fit.t), fit_k(g_fit.k) { g_k = k > 0 ? k : 1, g_sized = k > 0, g_fit.t = -1; }
TextScale::~TextScale() { g_k = keep, g_sized = sized, g_fit = {fit_t, fit_k}; }
TextRoom::TextRoom(float most) : keep(g_read) { g_read = std::max(1.0f, std::min(g_read, most)); }
TextRoom::~TextRoom() { g_read = keep; }

ListText::ListText() : keep(g_list_text) { g_list_text = true; }
ListText::~ListText() { g_list_text = keep; }

float TextW(Type t, const char* s) { return HasGlyph(s) ? Run(t, 0, 0, 0, s, nullptr, false) : RawW(t, s); }

float Text(Type t, float x, float mid, ImU32 col, const char* s, Align al, float maxw) {
    if (!s || !*s) return 0;
    const char* whole = s;
    float w = TextW(t, s);
    const auto was = g_fit;
    if (maxw > 0 && w > maxw && !g_exact && !g_list_text) {   // larger than its own size (text_size): only as large as it fits
        const float least = std::max(g_sized ? std::min(g_k, TypeK(t)) : 1.0f, Least(t));
        for (int i = 0; i < 3 && w > maxw && TypeK(t) > least; ++i)   // a face's sizes are not quite in proportion
            g_fit = {int(t), std::max(least, TypeK(t) * maxw / w * 0.995f)}, w = TextW(t, s);
    }
    const float y = mid - g_cap[t] * TypeK(t);
    std::string cut;
    if (maxw > 0 && w > maxw) {   // whole characters, then an ellipsis
        const float dots = RawW(t, "\xe2\x80\xa6");
        const char* e = s;
        while (*e) {
            const char* q = e;
            Decode(&q);
            if (Run(t, 0, 0, 0, s, q, false) + dots > maxw) break;
            e = q;
        }
        cut.assign(s, e);
        while (!cut.empty() && cut.back() == ' ') cut.pop_back();
        cut += "\xe2\x80\xa6";
        s = cut.c_str();
        w = TextW(t, s);
    }
    if (al == kC) x -= w * 0.5f;
    else if (al == kRt) x -= w;
    if (AloudOn()) AloudText({x, mid - 4, w, 8}, whole);
    if (HasGlyph(s)) Run(t, x, y, col, s, nullptr, true);
    else RawDraw(t, x, y, col, s);
    g_fit = was;
    return w;
}

float TextAt(Type t, float k, float x, float mid, ImU32 col, const char* s, Align al) {
    const TextScale own(k);    // a key within a text has a size of its own
    return Text(t, x, mid, col, s, al);
}

/* A line may break after a letter of the scripts that write without spaces (Chinese, Japanese, Korean's Hangul too). */
bool Unspaced(const char* c) {
    const unsigned char* u = reinterpret_cast<const unsigned char*>(c);
    if (u[0] < 0xE3 || u[0] > 0xEF || (u[1] & 0xC0) != 0x80) return false;
    const unsigned cp = (u[0] & 15u) << 12 | (u[1] & 63u) << 6 | (u[2] & 63u);
    return (cp >= 0x3000 && cp <= 0x9FFF) || (cp >= 0xAC00 && cp <= 0xD7AF) || (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0xFF00 && cp <= 0xFFEF);
}

float Para(Type t, float x, float y, float w, ImU32 col, const char* s, int max_lines, bool draw, bool center) {
    const float lh = LineH(t);
    int lines = 0;
    const char* p = s ? s : "";
    while (*p && lines < max_lines) {
        const char *best = nullptr, *q = p;
        while (*q && *q != '\n') {   // the last break that still fits
            const char* word = q;
            while (*word == ' ') ++word;
            while (*word && *word != ' ' && *word != '\n') {
                const bool cjk = Unspaced(word);
                ++word;
                while ((static_cast<unsigned char>(*word) & 0xC0) == 0x80) ++word;
                if (cjk || Unspaced(word)) break;   // (a break before or after one of them)
            }
            if (Run(t, 0, 0, 0, p, word, false) > w && best) break;
            best = q = word;
        }
        if (!best) best = p;
        if (best > p && Run(t, 0, 0, 0, p, best, false) > w) {   // one word wider than the line (a file's path): cut it where it fills it
            const char* end = best;
            best = p;
            for (const char* c = p; c < end;) {
                const char* n = c + 1;
                while (n < end && (static_cast<unsigned char>(*n) & 0xC0) == 0x80) ++n;   // whole UTF-8 characters
                if (best > p && Run(t, 0, 0, 0, p, n, false) > w) break;
                best = c = n;
            }
        }
        if (draw) Run(t, center ? x + (w - Run(t, 0, 0, 0, p, best, false)) * 0.5f : x, y + float(lines) * lh, col, p, best, true);
        ++lines;
        p = best;
        if (*p == '\n') ++p;
        else while (*p == ' ') ++p;
    }
    if (draw && AloudOn()) AloudText({x, y, w, float(lines) * lh}, s);
    return float(lines) * lh;
}

float Describe(Type t, float x, float y, float w, ImU32 col, const char* s, int max_lines, bool draw) {
    // is: as the disc writes it; means: our label for it
    static const struct { const char *is, *means; } kWhom[] = {
        {"One enemy", N_("One enemy")}, {"One Enemy", N_("One enemy")}, {"All enemies", N_("All enemies")}, {"One ally", N_("One ally")},
        {"All allies", N_("All allies")}, {"Self", N_("Self")}, {"Single", N_("One target")}, {"All", N_("All targets")},
        {"Enemies & All Allies", N_("Everyone")}};
    static const struct { const char* is; ImU32 col; } kElement[] = {
        {"Fire", IM_COL32(255, 132, 76, 255)}, {"Ice", IM_COL32(128, 216, 255, 255)}, {"Lightning", IM_COL32(255, 222, 96, 255)},
        {"Beam", IM_COL32(150, 172, 255, 255)}, {"Spirit", IM_COL32(204, 146, 255, 255)}};
    const char* end = s ? std::strchr(s, '\n') : nullptr;
    const std::string head = !s ? "" : end ? std::string(s, end) : std::string(s);
    std::vector<std::string> tag;
    for (size_t at = 0; at <= head.size();) {
        const size_t cut = std::min(head.find('/', at), head.size());
        std::string one = head.substr(at, cut - at);
        while (!one.empty() && one.back() == ' ') one.pop_back();
        while (!one.empty() && one.front() == ' ') one.erase(0, 1);
        if (!one.empty()) tag.push_back(one);
        at = cut + 1;
    }
    const char* whom = nullptr;
    if (!tag.empty())
        for (auto& k : kWhom) if (tag[0] == k.is) whom = k.means;
    if (!whom) return Para(t, x, y, w, col, s, max_lines, draw);
    tag[0] = _(whom);
    if (tag.size() > 1 && tag[1] == "ally") {   // ("One enemy / ally": a whole phrase, the rest by the pattern)
        // TR: %s: one of the targets ("One target", "All enemies"), shown when a move can also be used on the party
        tag[0] = !std::strcmp(whom, "One enemy") ? std::string(_("One enemy or ally")) : TS("%s or ally", _(whom));
        tag.erase(tag.begin() + 1);
    }
    float at = x, top = y, h;
    {   // the tags are labels, at the menus' size: not that of the sentences under them
        const TextScale label(0);
        h = std::max(32.0f, LineH(kLabel) * 0.92f);
        for (std::string& one : tag) {
            if (!one.compare(0, 9, "W (Press ")) {      // two of them on everybody, for a turn's six points
                const size_t g = one.find("\xee\x80");
                // TR: a tag of a move: it takes the W-Item's button (%s, its picture) and all of a turn's six action points
                one = g == std::string::npos ? std::string(_("W-Item: at 6 AP")) : TS("W-Item: %s at 6 AP", one.substr(g, 3).c_str());
            } else if (one == "S") one = _("Status");
            ImU32 ink = c::kText2;
            for (auto& e : kElement) if (!one.compare(0, std::strlen(e.is), e.is)) ink = e.col;
            one = _(one.c_str());   // the disc's words of a move (Near, Hit, Lightning...): the battle display's, translated there too
            const float tw = TextW(kLabel, one.c_str()) + 24;
            if (at > x && at + tw > x + w) at = x, top += h + 7;
            if (draw) {
                const R r{at, top, tw, h};
                Round(r, Fade(ink, ink == c::kText2 ? 0.13f : 0.17f), 7);
                Text(kLabel, r.cx(), r.cy(), ink, one.c_str(), kC);
            }
            at += tw + 7;
        }
    }
    top += h + 12;
    return top - y + (end ? Para(t, x, top, w, col, end + 1, max_lines, draw) : -12);
}

std::string Group(int64_t v) {   // the language's thousands mark (xsg_lang.h)
    char b[48];
    xsg_lang_group(b, sizeof b, static_cast<long long>(v));
    return b;
}

bool HasLetter(unsigned c) { return g_font[kBody] && g_font[kBody]->FindGlyphNoFallback(ImWchar(c)); }

void Num(Type t, float right, float mid, ImU32 col, int v, const char* suffix) {
    const std::string s = Group(v);
    if (AloudOn()) {           // the figure and its unit as one, not digit by digit
        const float at = right - TextW(t, s.c_str());
        AloudText({at, mid - 4, right - at, 8}, suffix && *suffix ? (s + " " + suffix).c_str() : s.c_str());
    }
    AloudQuiet(true);
    if (suffix && *suffix) {
        const Type st = t == kTitle ? kHead : t == kHead ? kRow : kMicro;
        right -= Text(st, right, mid + (kFaces[t].units - kFaces[st].units) * 0.29f, Fade(col, 0.7f), suffix, kRt) + 5;
    }
    const float cell = RawW(t, "0");
    for (size_t end = s.size(); end;) {
        size_t i = end - 1;
        while (i && (s[i] & 0xc0) == 0x80) --i;   // a whole character: the thousands mark may be a no-break space
        std::string one = s.substr(i, end - i);
        if (one == "\u00a0" || one == "\u202f") one = " ";   // (the figures' font has only the plain one)
        const bool digit = one[0] >= '0' && one[0] <= '9';
        const float w = digit ? cell : RawW(t, one.c_str());
        Text(t, right - w * 0.5f, mid, col, one.c_str(), kC);
        right -= w, end = i;
    }
    AloudQuiet(false);
}

void Icon(IconSize sz, const char* icon, float cx, float cy, ImU32 col) {
    ImFont* f = g_icon[sz];
    if (!f || !icon) return;
    const char* q = icon;
    const ImFontGlyph* g = f->FindGlyph(ImWchar(Decode(&q)));
    if (!g) return;
    const float ox = (g->X0 + g->X1) * 0.5f / g_fb, oy = (g->Y0 + g->Y1) * 0.5f / g_fb;
    ui.dl->AddText(f, f->FontSize / g_fb, {std::floor(cx * ui.s - ox + 0.5f), std::floor(cy * ui.s - oy + 0.5f)}, A(col), icon);
}

void IconAt(const char* icon, float cx, float cy, float size, ImU32 col) {
    const IconSize sz = size <= 30 ? kIcoS : size <= 46 ? kIcoM : kIcoL;
    ImFont* f = g_icon[sz];
    if (!f || !icon || size <= 0) return;
    const char* q = icon;
    const ImFontGlyph* g = f->FindGlyph(ImWchar(Decode(&q)));
    if (!g) return;
    const float px = Px(size), k = px / f->FontSize;
    ui.dl->AddText(f, px, {cx * ui.s - (g->X0 + g->X1) * 0.5f * k, cy * ui.s - (g->Y0 + g->Y1) * 0.5f * k}, A(col), icon);
}

/* ------------------------------------------------------------- shapes */
void Fill(const R& r, ImU32 col, float cut) {
    if (r.w <= 0 || r.h <= 0 || !(col >> 24)) return;
    if (cut <= 0) { ui.dl->AddRectFilled(P(r.x, r.y), P(r.r(), r.b()), A(col)); return; }
    CutPath(r, cut);
    ui.dl->PathFillConvex(A(col));
}
void Stroke(const R& r, ImU32 col, float th, float cut) {
    CutPath(r, cut);
    ui.dl->PathStroke(A(col), ImDrawFlags_Closed, std::max(1.0f, Px(th)));
}
void GradH(const R& r, ImU32 l, ImU32 rt) { ui.dl->AddRectFilledMultiColor(P(r.x, r.y), P(r.r(), r.b()), A(l), A(rt), A(rt), A(l)); }
void GradV(const R& r, ImU32 t, ImU32 b) { ui.dl->AddRectFilledMultiColor(P(r.x, r.y), P(r.r(), r.b()), A(t), A(t), A(b), A(b)); }
void Line(float x0, float y0, float x1, float y1, ImU32 col, float th) {
    if (x0 == x1 || y0 == y1) {   // on whole pixels
        const float w = std::max(1.0f, std::floor(Px(th) + 0.5f));
        const ImVec2 a = P(std::min(x0, x1), std::min(y0, y1)), b = P(std::max(x0, x1), std::max(y0, y1));
        ui.dl->AddRectFilled(a, {x0 == x1 ? a.x + w : b.x, y0 == y1 ? a.y + w : b.y}, A(col));
        return;
    }
    ui.dl->AddLine({Px(x0), Px(y0)}, {Px(x1), Px(y1)}, A(col), std::max(1.0f, Px(th)));
}
void Disc(float cx, float cy, float rad, ImU32 col) { ui.dl->AddCircleFilled({Px(cx), Px(cy)}, Px(rad), A(col), 0); }
void Ring(float cx, float cy, float rad, ImU32 col, float th) { ui.dl->AddCircle({Px(cx), Px(cy)}, Px(rad), A(col), 0, Px(th)); }
void Tri(ImVec2 a, ImVec2 b, ImVec2 d, ImU32 col) {
    ui.dl->AddTriangleFilled({Px(a.x), Px(a.y)}, {Px(b.x), Px(b.y)}, {Px(d.x), Px(d.y)}, A(col));
}
void Image(uint64_t tex, const R& r, ImVec2 u0, ImVec2 u1, ImU32 tint, float cut) {
    if (!tex || r.w <= 0 || r.h <= 0) return;
    const ImTextureID id = ImTextureID(tex);
    if (cut <= 0) { ui.dl->AddImage(id, P(r.x, r.y), P(r.r(), r.b()), u0, u1, A(tint)); return; }
    // the same outline as Fill's, as a fan with the picture's coordinates
    const ImVec2 a = P(r.x, r.y), b = P(r.r(), r.b());
    const float k = Px(cut);
    const ImVec2 pt[5] = {a, {b.x, a.y}, {b.x, b.y - k}, {b.x - k, b.y}, {a.x, b.y}};
    auto uv = [&](ImVec2 q) { return ImVec2(u0.x + (u1.x - u0.x) * (q.x - a.x) / (b.x - a.x), u0.y + (u1.y - u0.y) * (q.y - a.y) / (b.y - a.y)); };
    ui.dl->PushTextureID(id);
    ui.dl->PrimReserve(9, 5);
    const unsigned base = ui.dl->_VtxCurrentIdx;
    for (int i = 1; i < 4; ++i) {
        ui.dl->PrimWriteIdx(ImDrawIdx(base));
        ui.dl->PrimWriteIdx(ImDrawIdx(base + unsigned(i)));
        ui.dl->PrimWriteIdx(ImDrawIdx(base + unsigned(i) + 1));
    }
    for (const ImVec2& q : pt) ui.dl->PrimWriteVtx(q, uv(q), A(tint));
    ui.dl->PopTextureID();
}
void ImageFade(uint64_t tex, const R& r, float fade, ImU32 tint) {
    if (!tex || r.w <= 0 || r.h <= 0) return;
    const ImVec2 a = P(r.x, r.y), b = P(r.r(), r.b());
    const float m = a.x + (b.x - a.x) * fade;
    const ImU32 on = A(tint), off = on & 0x00ffffffu;
    ui.dl->PushTextureID(ImTextureID(tex));
    ui.dl->PrimReserve(12, 6);
    const unsigned base = ui.dl->_VtxCurrentIdx;
    for (unsigned i : {0u, 1u, 3u, 0u, 3u, 2u, 2u, 3u, 5u, 2u, 5u, 4u}) ui.dl->PrimWriteIdx(ImDrawIdx(base + i));
    ui.dl->PrimWriteVtx(a, {0, 0}, off);
    ui.dl->PrimWriteVtx({a.x, b.y}, {0, 1}, off);
    ui.dl->PrimWriteVtx({m, a.y}, {fade, 0}, on);
    ui.dl->PrimWriteVtx({m, b.y}, {fade, 1}, on);
    ui.dl->PrimWriteVtx({b.x, a.y}, {1, 0}, on);
    ui.dl->PrimWriteVtx(b, {1, 1}, on);
    ui.dl->PopTextureID();
}
void Poly(const ImVec2* pts, int n, ImU32 col) {
    for (int i = 0; i < n; ++i) ui.dl->PathLineTo(P(pts[i].x, pts[i].y));
    ui.dl->PathFillConvex(A(col));
}
void ImagePoly(uint64_t tex, const ImVec2* pts, int n, const R& pic, ImU32 tint) {
    if (!tex || n < 3 || pic.w <= 0 || pic.h <= 0) return;
    ui.dl->PushTextureID(ImTextureID(tex));
    ui.dl->PrimReserve((n - 2) * 3, n);
    const unsigned base = ui.dl->_VtxCurrentIdx;
    for (int i = 1; i < n - 1; ++i) {
        ui.dl->PrimWriteIdx(ImDrawIdx(base));
        ui.dl->PrimWriteIdx(ImDrawIdx(base + unsigned(i)));
        ui.dl->PrimWriteIdx(ImDrawIdx(base + unsigned(i) + 1));
    }
    for (int i = 0; i < n; ++i)
        ui.dl->PrimWriteVtx(P(pts[i].x, pts[i].y), {(pts[i].x - pic.x) / pic.w, (pts[i].y - pic.y) / pic.h}, A(tint));
    ui.dl->PopTextureID();
}
void PushClip(const R& r) { ui.dl->PushClipRect(P(r.x, r.y), P(r.r(), r.b()), true); }
void PopClip() { ui.dl->PopClipRect(); }

void Round(const R& r, ImU32 col, float rad) {
    if (r.w > 0 && r.h > 0) ui.dl->AddRectFilled(P(r.x, r.y), P(r.r(), r.b()), A(col), Px(rad));
}
void Glow(float cx, float cy, float rx, float ry, ImU32 col) {
    constexpr int n = 28;
    const ImU32 in = A(col), out = in & 0x00ffffffu;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    ui.dl->PrimReserve(n * 3, n + 1);
    const unsigned base = ui.dl->_VtxCurrentIdx;
    for (unsigned i = 0; i < n; ++i) {
        ui.dl->PrimWriteIdx(ImDrawIdx(base));
        ui.dl->PrimWriteIdx(ImDrawIdx(base + 1 + i));
        ui.dl->PrimWriteIdx(ImDrawIdx(base + 1 + (i + 1) % n));
    }
    ui.dl->PrimWriteVtx({Px(cx), Px(cy)}, uv, in);
    for (int i = 0; i < n; ++i) {
        const float a = float(i) * 6.2831853f / n;
        ui.dl->PrimWriteVtx({Px(cx + rx * std::cos(a)), Px(cy + ry * std::sin(a))}, uv, out);
    }
}
void Ambient() {
    const float t = ui.motion ? float(std::fmod(ui.t, 3600.0)) : 40;
    Glow(ui.W * (0.20f + 0.05f * std::sin(t * 0.11f)), 210 + 60 * std::sin(t * 0.09f), ui.W * 0.42f, 520, IM_COL32(52, 96, 190, 58));
    Glow(ui.W * (0.84f + 0.04f * std::sin(t * 0.08f + 2)), 880 + 50 * std::sin(t * 0.10f + 1), ui.W * 0.40f, 480, IM_COL32(38, 78, 168, 52));
    for (int i = 0; i < 46; ++i) {      // dust: slowly up, each at its own pace, brighter now and then
        const float a = std::fmod(float(i) * 0.6180339f, 1.0f), b = std::fmod(float(i) * 0.7548777f, 1.0f), c_ = std::fmod(float(i) * 0.5698403f, 1.0f);
        const float y = 1.06f - std::fmod(b + t * (0.006f + 0.010f * c_), 1.12f), x = a + 0.012f * std::sin(t * (0.2f + 0.3f * c_) + float(i));
        const float lit = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(t * (0.5f + a) + float(i) * 2));
        Disc(ui.W * x, 1080 * y, 1.1f + 1.7f * c_, IM_COL32(170, 204, 255, int(64 * lit)));
    }
}
void Edge(const R& r, float cut) {
    const ImU32 lit = IM_COL32(150, 186, 255, 62);
    GradH({r.x, r.y, r.w * 0.72f, 1.5f}, lit, Fade(lit, 0));
    if (cut > 0) Line(r.r() - cut, r.b() - 0.5f, r.r() - 0.5f, r.b() - cut, IM_COL32(150, 186, 255, 74), 1.5f);
}
void Panel(const R& r) {
    Fill(r, c::kPanel, 18);
    GradV({r.x, r.y, r.w, std::min(r.h * 0.5f, 140.0f)}, IM_COL32(96, 136, 214, 15), IM_COL32(96, 136, 214, 0));
    Edge(r, 18);
}

namespace {
/* The gold slab: lighter towards its top; where it lands a light runs along it, a press flashes in it. */
void Gold(const R& r, float cut) {
    if (!ui.motion || r.w <= 0) { Fill(r, c::kGold, cut); return; }
    Lit_* at = nullptr;
    const auto same = [&](const R& o) { return std::fabs(o.x - r.x) < 24 && std::fabs(o.w - r.w) < 2 && std::fabs(o.y - r.y) < r.h * 0.55f; };
    for (Lit_& f : g_lit) if (f.frame + 1 == g_frame && same(f.r)) at = &f;
    if (!at) {   // it has moved here, or it is new
        for (Lit_& f : g_lit) if (f.frame + 1 == g_frame && std::fabs(f.r.x - r.x) + std::fabs(f.r.y - r.y) < 500) at = &f;
        const bool from = at != nullptr;
        for (Lit_& f : g_lit) if (!at && f.frame + 1 < g_frame) at = &f;
        if (!at) { Fill(r, c::kGold, cut); return; }
        if (from) at->old = at->r, at->left = ui.t;
        else at->left = -10;
        at->since = ui.t;
    }
    at->r = r;
    at->frame = g_frame;
    const float gone = float((ui.t - at->left) / 0.17), t = float(ui.t - at->since);
    if (gone < 1) Fill(at->old, Fade(c::kGold, 0.34f * (1 - gone) * (1 - gone)), cut);
    Fill(r, c::kGold, cut);
    GradV({r.x, r.y, r.w, r.h * 0.55f}, IM_COL32(255, 236, 184, 74), IM_COL32(255, 236, 184, 0));
    if (t < 0.42f) {
        const float w = std::min(150.0f, r.w * 0.5f), x = r.x - w + (r.w + w) * Out(t / 0.42f), a = 1 - t / 0.42f;
        PushClip({r.x, r.y, r.w - cut, r.h});
        const ImU32 lit = IM_COL32(255, 250, 232, int(150 * a));
        GradH({x, r.y, w * 0.5f, r.h}, Fade(lit, 0), lit);
        GradH({x + w * 0.5f, r.y, w * 0.5f, r.h}, lit, Fade(lit, 0));
        PopClip();
    }
    if (const float p = float(ui.t - g_ok); at->since < g_ok && p < 0.3f) Fill(r, IM_COL32(255, 255, 255, int(120 * std::exp(-p * 13))), cut);
}
}  // namespace

void Slab(const R& r, Look l, float cut) {
    switch (l) {
    case kFocus: AloudFocus(r), Gold(r, cut); break;
    case kCurrent:             // raised, with the gold edge the current portrait has too
        Fill(r, c::kRaised, cut);
        Fill({r.x, r.y, 4, r.h}, c::kGold);
        break;
    case kHover: Fill(r, IM_COL32(255, 255, 255, 20), cut); break;
    default: break;
    }
}
void Frame(const char* group, const R& r, float cut) {
    AloudFrameFocus(r);
    const R q{Ease(Key(group, 1), r.x, 34), Ease(Key(group, 2), r.y, 34), Ease(Key(group, 3), r.w, 34), Ease(Key(group, 4), r.h, 34)};
    const float in = In(Key(group, 5), 0.12f), beat = ui.motion ? 0.5f + 0.5f * float(std::sin(ui.t * 3)) : 0.5f, keep = ui.a;
    ui.a *= in;
    Stroke(q.in(-7), Fade(c::kGold, 0.10f + 0.10f * beat), 6, cut + 4);
    Stroke(q.in(-3), c::kGold, 4, cut + 1);
    if (const float p = float(ui.t - g_ok); p < 0.3f) Stroke(q.in(-3), IM_COL32(255, 255, 255, int(255 * std::exp(-p * 12))), 4, cut + 1);
    ui.a = keep;
}
ImU32 InkOf(Look l, bool enabled) {
    if (l == kFocus && !enabled) AloudOff();
    if (l == kFocus) return enabled ? c::kInk : Mix(c::kInk, c::kGold, 0.42f);
    return enabled ? (l == kCurrent ? c::kGold : c::kText) : c::kText3;
}
ImU32 Ink2Of(Look l, bool enabled) {
    if (l == kFocus) return Mix(c::kInk, c::kGold, enabled ? 0.28f : 0.45f);
    return enabled ? c::kText2 : c::kText3;
}

/* ------------------------------------------------------------- motion */
uint64_t Key(const char* name, int i, int j) {
    uint64_t h = 1469598103934665603ull;
    for (; *name; ++name) h = (h ^ static_cast<unsigned char>(*name)) * 1099511628211ull;
    h = (h ^ uint64_t(uint32_t(i))) * 1099511628211ull;
    return (h ^ uint64_t(uint32_t(j))) * 1099511628211ull;
}
float Ease(uint64_t key, float target, float rate) {
    auto it = g_motion.find(key);
    if (it == g_motion.end()) it = g_motion.emplace(key, Motion{target, ui.t}).first;
    Motion& m = it->second;
    if (!ui.motion) m.v = target;
    m.v += (target - m.v) * (1 - std::exp(-rate * ui.dt));
    if (std::fabs(target - m.v) < 0.001f * std::max(1.0f, std::fabs(target))) m.v = target;
    m.used = ui.t;
    return m.v;
}
float Follow(float rate) { return ui.motion ? 1 - std::exp(-rate * ui.dt) : 1; }
float Smooth(float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3 - 2 * t); }
float Out(float t) { t = 1 - std::clamp(t, 0.0f, 1.0f); return 1 - t * t * t; }
double Since(uint64_t key) {
    auto it = g_born.find(key);
    if (it == g_born.end() || ui.t - it->second.asked > 0.25) it = g_born.insert_or_assign(key, Born{ui.t, ui.t}).first;
    it->second.asked = ui.t;
    return ui.t - it->second.at;
}
float In(uint64_t key, float dur, float delay) {
    const double t = Since(key);
    return ui.motion && ui.t - t >= g_settled ? Out(float(t - delay) / dur) : 1;
}
void Again(uint64_t key) { g_born.erase(key); }
void Resumed() { g_resumed = true; }

/* ------------------------------------------------------------- prompts */
namespace {
bool Rgb(ImU32 a, ImU32 b) { return (a & 0xffffff) == (b & 0xffffff); }

/* The event slot's pictures, the enemies' types, a sign: what the battle's texts have between their words */
float Badge(int glyph, float x, float cy, float h, ImU32 col, bool draw) {
    if (glyph == PM_GLYPH_MALE) {
        if (draw) {
            const float rad = h * 0.21f, cx = x + h * 0.3f, y = cy + h * 0.1f, e = rad * 0.72f, th = h * 0.09f;
            Ring(cx, y, rad, col, th);
            const float tx = cx + rad * 1.95f, ty = y - rad * 1.95f, k = rad * 0.95f;
            ui.dl->AddLine({Px(cx + e), Px(y - e)}, {Px(tx), Px(ty)}, A(col), Px(th));
            ui.dl->AddLine({Px(tx - k), Px(ty)}, {Px(tx + th * 0.5f), Px(ty)}, A(col), Px(th));
            ui.dl->AddLine({Px(tx), Px(ty)}, {Px(tx), Px(ty + k)}, A(col), Px(th));
        }
        return h * 0.78f;
    }
    if (glyph <= PM_GLYPH_SLOT_POINTS) {
        static const struct { const char* icon; ImU32 col; } kSlot[] = {
            {ic::kMinus, c::kText3}, {ic::kCrosshair, c::kCrit}, {ic::kLightning, c::kBoost}, {ic::kStar, c::kPoints}};
        const auto& s = kSlot[glyph - PM_GLYPH_SLOT_NONE];
        const float w = h * 1.06f;
        if (draw) {
            const R r{x, cy - w * 0.5f, w, w};
            Round(r, Mix(IM_COL32(16, 24, 42, 255), s.col, 0.16f), h * 0.2f);
            ui.dl->AddRect(P(r.x, r.y), P(r.r(), r.b()), A(Fade(s.col, 0.7f)), Px(h * 0.2f), 0, std::max(1.0f, Px(h * 0.05f)));
            if (glyph == PM_GLYPH_SLOT_NONE) Ring(r.cx(), r.cy(), h * 0.2f, s.col, h * 0.08f);
            else IconAt(s.icon, r.cx(), r.cy(), h * 0.8f, s.col);
        }
        return w;
    }
    static const struct { const char* word; ImU32 col; } kType_[] = {{"Bio", c::kBio}, {"Mech", c::kMech}, {"Gnosis", c::kGnosis}};
    const bool word = glyph <= PM_GLYPH_GNOSIS;
    const auto& t = kType_[(glyph - PM_GLYPH_BIO) % 3];
    const char one[2] = {t.word[0], 0};
    const char* s = word ? t.word : one;
    const float k = h * 0.9f / 27, w = word ? TextAt(kMicro, k, 0, 0, 0, s) + h * 0.56f : h * 0.84f;
    if (draw) {
        const R r{x, cy - h * 0.42f, w, h * 0.84f};
        Round(r, t.col, h * 0.16f);
        TextAt(kMicro, k, r.cx(), r.cy(), c::kInk, s, kC);
    }
    return w;
}
}  // namespace

/* How high a cap of `h` is drawn: its print is no smaller than the least type, and the cap grows no further than that print needs */
static float CapPrint(float h) { return std::max(h * 0.76f, kLeastPx / ui.s); }
float CapH(float h) { return std::max(h, CapPrint(h) * 1.04f); }

/* A key as it lies on the desk: its light top, the side under it, what is printed on it. */
float KeyCap(const char* s, float x, float cy, float h, ImU32 col, bool draw) {
    const float want = CapPrint(h);
    h = CapH(h);
    const Type t = want <= 21 ? kMicro : want <= 31 ? kNum : kHead;
    const float k = want / kFaces[t].units;
    struct Exact { bool keep = g_exact; Exact() { g_exact = true; } ~Exact() { g_exact = keep; } } exact;
    float tw;
    {
        const TextScale own(k);
        tw = TextW(t, s);
    }
    const float w = std::max(h, tw + h * 0.6f);
    if (!draw) return w;
    const ImU32 top = Rgb(col, c::kInk) ? c::kText : col | 0xff000000u;
    const float a = float(col >> 24) / 255, rad = h * 0.2f, side = std::max(1.0f, h * 0.1f);
    const R r{x, cy - h * 0.5f, w, h};
    Round({r.x, r.y + side, r.w, r.h - side}, Fade(Mix(top, c::kInk, 0.5f), a), rad);
    Round({r.x, r.y, r.w, r.h - side}, Fade(top, a), rad);
    TextAt(t, k, r.cx(), r.cy() - side * 0.5f, Fade(c::kInk, a), s, kC);
    /* Barlow's Q has only a stub of a tail under its bowl, under two pixels at a hint's size: the Q key read as a 0.
       A tail across the bowl's lower right, as on a keyboard's print (all three faces here are Barlow Condensed:
       its capitals are 0.70 of the size high, its Q 0.46 wide). */
    if (s[0] == 'Q' && !s[1]) {
        const float mid = r.cy() - side * 0.5f;
        ui.dl->AddLine(P(r.cx() + want * 0.03f, mid + want * 0.16f), P(r.cx() + want * 0.25f, mid + want * 0.45f),
                       A(Fade(c::kInk, a)), Px(want * 0.1f));
    }
    return w;
}
float PadButton(int button, float x, float cy, float h, bool draw, ImU32 col) {
    if (!xsgui::PromptIcon(button)) return 0;
    const uint32_t light = (col & 255) * 3 + (col >> 8 & 255) * 6 + (col >> 16 & 255);   // of 2550
    const ImU32 tint = col >> 24 && light < 500 ? col : IM_COL32_WHITE;
    if (draw) xsgui::PromptDraw(ui.dl, button, {Px(x + h * 0.56f), Px(cy)}, Px(h * 1.12f), ui.a, g_fb, tint);
    return h * 1.12f;
}

static double g_tab_key_t[kBtns];   // when a tab row's key was last put beside it: AloudHints names those too
float Prompt(int btn, float x, float cy, float h, bool draw) {
    if (btn >= 0 && btn < kBtns) g_tab_key_t[btn] = ui.t;
#ifdef XSG_GPU_SDL
    // the tabs are clicked with the mouse: the keys beside them keep their room (nothing moves) but are not drawn
    if (ui.device == kMouse && (btn == kPrev || btn == kNext || btn == kPrevSub || btn == kNextSub || btn == kAlt2)) draw = false;
    if (ui.device == kPad) {   // the buttons PadInput (pcui.cpp) reads, as the bindings make them (menu_keys.cpp)
        const int b = MenuPadShown(btn);
        if (b < 0) return 0;
        if (xsgui::PromptFamily() != 3)
            if (const float w = PadButton(xsginput::PromptOfPadButton(b), x, cy, h, draw)) return w;
        return KeyCap(xsginput::PadLabel(b).c_str(), x, cy, h, c::kText, draw);
    }
    const int sc = MenuKeyShown(btn);
    return sc < 0 ? 0 : KeyCap(xsginput::KeyLabel(sc).c_str(), x, cy, h, c::kText, draw);
#else
    (void)btn, (void)x, (void)cy, (void)h, (void)draw;
    return 0;
#endif
}

// the PS2 pad's bits of PM_GLYPH_CIRCLE.., for the key or button bound to it (xsg_input)
static const uint32_t kMask[] = {0x0020, 0x0040, 0x0080, 0x0010, 0x0004, 0x0008, 0x0001, 0x0002, 0x0800, 0x0100, 0x1000, 0x4000, 0x8000, 0x2000};

float PromptPs2(int glyph, float x, float cy, float h, ImU32 col, bool draw) {
    const int i = glyph - PM_GLYPH_CIRCLE;
    if (glyph >= PM_GLYPH_SLOT_NONE && glyph <= PM_GLYPH_LAST) return Badge(glyph, x, cy, h, col, draw);
    if (glyph == PM_GLYPH_LSTICK || glyph == PM_GLYPH_RSTICK) return PadButton(glyph == PM_GLYPH_LSTICK ? xsgui::kStickL : xsgui::kStickR, x, cy, h, draw, col);
    if (glyph == PM_GLYPH_DPAD) {
        if (ui.device == kPad && xsgui::PromptFamily() != 3) return PadButton(xsgui::kPadAll, x, cy, h, draw, col);
        float w = 0;
        for (int g : {PM_GLYPH_UP, PM_GLYPH_LEFT, PM_GLYPH_DOWN, PM_GLYPH_RIGHT}) w += PromptPs2(g, x + w, cy, h, col, draw) + h * 0.12f;
        return w - h * 0.12f;
    }
    if (i < 0 || i >= int(sizeof kMask / sizeof kMask[0])) return 0;
    if (ui.device == kPad && xsgui::PromptFamily() != 3) {
        uint32_t mask = kMask[i];
        if (glyph == PM_GLYPH_SELECT) {   // View opens the system screen; Xenocard takes the left stick's click for it
            mask = 0x0200;
            for (auto& [b, m] : xsginput::PadBinds()) if (m == kMask[i] && b != 4 /* SDL_GAMEPAD_BUTTON_BACK */) mask = kMask[i];
        }
        for (auto& [b, m] : xsginput::PadBinds())
            if (m == mask) {
                if (const float w = PadButton(xsginput::PromptOfPadButton(b), x, cy, h, draw, col)) return w;
                return KeyCap(xsginput::PadLabel(b, xsgui::PromptFamily()).c_str(), x, cy, h, col, draw);   // "Options": a word on the pad too
            }
    }
    const std::string key = xsginput::KeyNameFor(kMask[i]);
    return KeyCap(key.empty() ? "\xe2\x80\x93" : key.c_str(), x, cy, h, col, draw);
}

std::string PromptWord(int glyph) {
    switch (glyph) {
    case PM_GLYPH_SLOT_CRITICAL: return _("Critical");
    case PM_GLYPH_SLOT_BOOST: return _("Boost");
    case PM_GLYPH_SLOT_POINTS: return _("Points");
    case PM_GLYPH_BIO: case PM_GLYPH_BIO1: return "Bio";
    case PM_GLYPH_MECH: case PM_GLYPH_MECH1: return "Mech";
    case PM_GLYPH_GNOSIS: case PM_GLYPH_GNOSIS1: return "Gnosis";
    case PM_GLYPH_LSTICK: return _("the left stick");
    case PM_GLYPH_RSTICK: return _("the right stick");
    case PM_GLYPH_DPAD: return _("the arrow buttons");
    default: break;
    }
    const int i = glyph - PM_GLYPH_CIRCLE;
    if (i < 0 || i >= int(sizeof kMask / sizeof kMask[0])) return "";
    if (ui.device == kPad)     // the button bound to it, as PromptPs2 draws it
        for (auto& [b, m] : xsginput::PadBinds())
            if (m == kMask[i]) return xsginput::PadLabel(b, xsgui::PromptFamily());
    return xsginput::KeyNameFor(kMask[i]);
}

void Hint(int btn, const char* label) {
    if (ui.block) return;
    for (const HintItem& h : g_hints)
        if (h.btn == btn) return;   // the page said it first (its "Back", not the shell's "Close")
    g_hints.push_back({btn, label});
}

/* A hint's button: the key or pad button bound to it; with the mouse in use the mouse's own way (a click takes,
   a right click goes back), and the rest are buttons to click (HintsDraw) */
static float HintGlyph(int btn, float x, float cy, bool draw) {
    const float h = 27 * TypeK(kLabel);    // as large as its label grows ([display] text_size, a small screen's least size)
    if (ui.device != kMouse) return Prompt(btn, x, cy, h, draw);
    const int m = btn == kOk ? xsgui::kMouseLeft : btn == kBack ? xsgui::kMouseRight : -1;
    return m < 0 ? 0 : PadButton(m, x, cy, h, draw);
}

float HintsW() {
    float w = 0, x = 0;
    for (const HintItem& h : g_hints) {
        const float pw = HintGlyph(h.btn, x, 0, false);
        w += pw + (pw > 0 ? 9 : 0) + TextW(kLabel, h.label.c_str()) + (ui.device == kMouse ? 30 : 36);
    }
    return w;
}

void HintsDraw(const R& bar) {
    const AloudHush hush;      // read on a key (AloudHints), not with the focus
    const bool mouse = ui.device == kMouse;
    float x = bar.x, k = 1;
    if (const float all = HintsW(); all > bar.w + 1) {          // longer words than fit: the labels give up the room
        float words = 0;
        for (const HintItem& h : g_hints) words += TextW(kLabel, h.label.c_str());
        if (words > 0) k = std::max(0.35f, 1 - (all - bar.w) / words);
    }
    for (const HintItem& h : g_hints) {
        const float pw = HintGlyph(h.btn, x, bar.cy(), false), tw = TextW(kLabel, h.label.c_str()) * k, gap = pw > 0 ? 9 : 0;
        const float hh = std::max(44.0f, 27 * TypeK(kLabel) + 17);
        const R hot = mouse ? R{x - 8, bar.cy() - hh * 0.5f, pw + gap + tw + 16, hh} : R{x - 8, bar.y, pw + tw + 26, bar.h};
        const bool over = Over(hot);
        const float lit = Ease(Key("hint", h.btn), over ? 1.0f : 0.0f, 22);
        if (mouse) Fill(hot, IM_COL32(255, 255, 255, int(12 + 20 * lit)), 8), Stroke(hot, IM_COL32(255, 255, 255, int(40 + 50 * lit)), 1.5f, 8);
        else if (lit > 0.01f) Fill(hot, IM_COL32(255, 255, 255, int(20 * lit)), 8);
        const bool now = ui.nav.hit[h.btn] || (over && ui.nav.click);     // the button goes down with the press
        if (now) Again(Key("hint press", h.btn)), Since(Key("hint press", h.btn));
        const double down = g_born.count(Key("hint press", h.btn)) ? Since(Key("hint press", h.btn)) : 1;
        HintGlyph(h.btn, x, bar.cy() + (ui.motion ? 3 * float(std::exp(-down * 16)) : 0), true);
        Text(kLabel, x + pw + gap, bar.cy(), over || mouse ? c::kText : c::kText2, h.label.c_str(), kL, k < 1 ? tw : 0);
        if (over && ui.nav.click) PressNext(Btn(h.btn));   // as the button itself, next frame
        x += pw + gap + tw + (mouse ? 30 : 36);
    }
}

void AloudHints() {
    if (!AloudOn()) return;
    const auto key = [](int btn) {
        std::string k;
#ifdef XSG_GPU_SDL
        if (ui.device == kPad) {
            if (const int b = MenuPadShown(btn); b >= 0) k = xsginput::PadLabel(b, xsgui::PromptFamily());
        } else if (const int sc = MenuKeyShown(btn); sc >= 0) {
            k = xsginput::KeyLabel(sc);
        }
#else
        (void)btn;
#endif
        return k;
    };
    std::vector<std::string> said;
    for (const HintItem& h : g_hints) {
        const std::string k = key(h.btn);
        // TR: a hint read aloud: the key, and what it does ("Enter: Change")
        said.push_back(k.empty() ? h.label : TS("%s: %s", k.c_str(), h.label.c_str()));
    }
    // the keys drawn beside a row of tabs, which the hint bar leaves out
    const struct { int prev, next; const char* what; } kTabs[] = {{kPrev, kNext, N_("switch tabs")}, {kPrevSub, kNextSub, N_("switch the tabs below")}};
    for (const auto& t : kTabs) {
        bool hinted = false;
        for (const HintItem& h : g_hints) hinted |= h.btn == t.prev || h.btn == t.next;
        const std::string a = key(t.prev), b = key(t.next);
        if (hinted || ui.t - std::max(g_tab_key_t[t.prev], g_tab_key_t[t.next]) > 0.25 || (a.empty() && b.empty())) continue;
        // TR: read aloud: the two keys that go through a row of tabs, and that they do ("Q, E: switch tabs")
        said.push_back(TS("%s, %s: %s", a.c_str(), b.c_str(), _(t.what)));
    }
    std::string all;
    for (const std::string& one : said) all += (all.empty() ? "" : ". ") + one;
    AloudNow(all.empty() ? std::string(_("No hints here.")) : all);
}

void Toast(const char* msg, bool bad, bool sound) {
    if (!msg || !*msg) return;
    AloudNow(msg);
    g_toast.msg = msg;
    g_toast.t = ui.t;
    g_toast.bad = bad;
    if (bad && sound) Sfx(PM_SFX_DENY);
}
void ToastClear() { g_toast.msg.clear(); }
static float ToastLife() { return 1.6f + float(g_toast.msg.size()) * 0.035f; }
bool ToastUp(double t) { return !g_toast.msg.empty() && t - g_toast.t <= ToastLife(); }
void ToastDraw() {
    const float age = float(ui.t - g_toast.t), life = ToastLife();
    if (age > life || g_toast.msg.empty()) return;
    const float a = std::min(1.0f, (life - age) / 0.25f), w = TextW(kRow, g_toast.msg.c_str()) + 92;
    const R spot{(ui.W - w) * 0.5f - 10, 918, w + 20, 74};
    const Place p = Clear(Key("clear toast"), &spot);
    if (p.held) g_toast.t = ui.t;       // "Autosaved." while somebody talks: it shows its whole time once they have done
    const float keep = ui.a;
    ui.a *= a * p.show;
    const float shake = g_toast.bad && ui.motion ? 9 * std::exp(-age * 11) * std::sin(age * 58) : 0;    // a refusal shakes its head
    const R r{(ui.W - w) * 0.5f + shake, 918 + (ui.motion ? (1 - Out(age / 0.18f)) * 16 : 0), w, 58};
    const ImU32 col = g_toast.bad ? c::kWarn : c::kUp;
    Fill(r, IM_COL32(20, 28, 46, 250), 12);
    Edge(r, 12);
    Fill({r.x, r.y, 5, r.h}, col);
    GradH({r.x + 5, r.y, 120, r.h}, Fade(col, 0.16f), Fade(col, 0));
    Icon(kIcoS, g_toast.bad ? ic::kWarning : ic::kCheckCircle, r.x + 34, r.cy(), col);
    AloudQuiet(true);          // said when it came (Toast), and not a part of what it lies over
    Text(kRow, r.x + 60, r.cy(), c::kText, g_toast.msg.c_str());
    AloudQuiet(false);
    ui.a = keep;
}

/* ------------------------------------------------------------- widgets */
void Bar(const R& r, uint64_t key, float v, float max, ImU32 col, float ghost) {
    Fill(r, c::kWell);
    if (max <= 0) return;
    const float now = std::clamp(Ease(key, v, 10) / max, 0.0f, 1.0f) * In(key ^ 7, 0.42f, 0.04f);   // it fills as it comes up
    const auto shine = [&](float w) { if (r.h >= 5 && w > 0) Fill({r.x, r.y, w, std::max(1.0f, r.h * 0.34f)}, IM_COL32(255, 255, 255, 58)); };
    if (ghost >= 0) {
        const float g = std::clamp(ghost / max, 0.0f, 1.0f);
        const float beat = ui.motion ? 0.42f + 0.16f * float(std::sin(ui.t * 5)) : 0.45f;
        if (g > now) Fill({r.x + r.w * now, r.y, r.w * (g - now), r.h}, Fade(col, beat));
        Fill({r.x, r.y, r.w * std::min(now, g), r.h}, col);
        shine(r.w * std::min(now, g));
        if (g < now) Fill({r.x + r.w * g, r.y, r.w * (now - g), r.h}, Fade(c::kDown, 0.75f));
        return;
    }
    if (now > 0) Fill({r.x, r.y, std::max(r.w * now, 2.0f), r.h}, col), shine(r.w * now);
}

bool Button(const R& r, const char* label, bool focus, bool enabled, const char* icon) {
    const Look l = focus ? kFocus : Over(r) ? kHover : kPlain;
    if (l != kFocus) Fill(r, c::kRaised, 9);
    Slab(r, l);
    const float iw = icon ? 38.0f : 0.0f, room = std::max(0.0f, r.w - 28 - iw), tw = std::min(TextW(kRowB, label), room);
    const float x = r.cx() - (tw + iw) * 0.5f;
    if (icon) Icon(kIcoS, icon, x + 13, r.cy(), InkOf(l, enabled));
    Text(kRowB, x + iw, r.cy(), InkOf(l, enabled), label, kL, room);   // (a longer label, as a language may have, is cut)
    return (focus && Hit(kOk)) || Clicked(r);
}

int ListInput(List& l, const R& area, float row_h, int n, bool focus) {
    const float content = float(n) * row_h, room = std::max(0.0f, content - area.h);
    l.sel = std::clamp(l.sel, 0, std::max(0, n - 1));
    int act = -1;
    bool keep = false;   // scroll so the selection shows
    l.clicked = false;
    if (focus && n) {
        const int was = l.sel;
        if (Hit(kUp)) l.sel = l.sel > 0 ? l.sel - 1 : n - 1, keep = true;
        if (Hit(kDown)) l.sel = l.sel < n - 1 ? l.sel + 1 : 0, keep = true;
        if (l.sel != was) Sfx(PM_SFX_MOVE);
        if (Hit(kOk)) act = l.sel;
    }
    if (focus && n) AloudList(l.sel, n, area);
    if (n && Over(area)) {
        if (ui.nav.wheel != 0) l.target -= ui.nav.wheel * row_h * 3;
        const int i = int((ui.nav.mouse.y - area.y + l.scroll) / row_h);
        if (ui.nav.click && i >= 0 && i < n && ui.nav.mouse.x < area.r() - (room > 0 ? 16 : 0)) {
            if (focus && i == l.sel) act = i;
            else l.sel = i, l.clicked = true, Sfx(PM_SFX_MOVE);
        }
    }
    if (keep) {
        const float y = float(l.sel) * row_h, pad = row_h;   // one row of context
        if (y - pad < l.target) l.target = y - pad;
        if (y + row_h + pad > l.target + area.h) l.target = y + row_h + pad - area.h;
    }
    l.target = std::clamp(l.target, 0.0f, room);
    l.scroll += (l.target - l.scroll) * Follow(26);
    if (std::fabs(l.target - l.scroll) < 0.5f) l.scroll = l.target;
    l.scroll = std::clamp(l.scroll, 0.0f, room);
    return act;
}

void ListFrame(List& l) {
    if (ui.t - l.seen > 0.25) l.born = ui.t;
    l.seen = ui.t;
}
float ListIn(const List& l, int i, R* r) {
    if (!ui.motion) return 1;
    const float k = Out(float(ui.t - l.born - 0.016 * std::min(i, 14)) / 0.16f);
    r->x += (1 - k) * 22;
    return k;
}

void ListScrollbar(List& l, const R& area, float row_h, int n) {
    const float content = float(n) * row_h;
    if (content <= area.h + 1) { l.dragging = false; return; }
    const R track{area.r() - 7, area.y, 5, area.h};
    const float h = std::max(40.0f, area.h * area.h / content), room = content - area.h;
    const R grab{track.x - 8, track.y, 21, track.h};
    if (!ui.nav.held) l.dragging = false;
    if (Clicked(grab)) {       // the slider stays under the mouse where it was taken; pressed beside it, it comes there
        const float on = ui.nav.mouse.y - area.y - (area.h - h) * (l.scroll / room);
        l.dragging = true, l.grip = on >= 0 && on < h ? on : h * 0.5f;
    }
    if (l.dragging) l.target = l.scroll = std::clamp((ui.nav.mouse.y - area.y - l.grip) / (area.h - h), 0.0f, 1.0f) * room;
    Fill(track, c::kWell);
    Fill({track.x, area.y + (area.h - h) * (l.scroll / room), track.w, h}, Over(grab) || l.dragging ? c::kText2 : c::kText3);
}

static float g_tabs_end;
float TabsEnd() { return g_tabs_end; }

bool Tabs(const R& r, const char* const* names, int n, int* cur, Type t, float pad, const uint32_t dim) {
    float x = r.x, to = r.x, tow = 0, sum = 0;
    bool changed = false;
    for (int i = 0; i < n; ++i) sum += TextW(t, _(names[i]));   // the names are a table's (N_): translated here
    // a language's names too long for the row (the next tab's button after it): each its share, its name fitted to it
    const float room = r.w - 80 - float(n) * (pad * 2 + 4), k = sum > room && room > 0 ? room / sum : 1;
    auto width = [&](int i) { return TextW(t, _(names[i])) * k + pad * 2; };
    for (int i = 0; i < n; ++i) {
        const float w = width(i);
        if (i == *cur) to = x, tow = w;
        x += w + 4;
    }
    g_tabs_end = x;
    if (AloudOn() && *cur >= 0 && *cur < n) {   // a tab bar that comes up, or another tab: said before the focus
        static std::unordered_map<uint64_t, std::pair<int, double>> seen;
        auto& [was, at] = seen[Key("tabs aloud", int(r.x), int(r.y))];
        if (ui.t - at > 0.3 || was != *cur) AloudPage(_(names[*cur]));
        was = *cur, at = ui.t;
    }
    // the slab slides over to the new one, and the words turn dark as it reaches them
    const R s{Ease(Key("tabs x", int(r.x), int(r.y)), to, 34), r.y, Ease(Key("tabs w", int(r.x), int(r.y)), tow, 34), r.h};
    if (tow > 0) {
        Fill(s, c::kGold, 9);
        GradV({s.x, s.y, s.w, s.h * 0.55f}, IM_COL32(255, 236, 184, 74), IM_COL32(255, 236, 184, 0));
    }
    x = r.x;
    for (int i = 0; i < n; ++i) {
        const float w = width(i);
        const R q{x, r.y, w, r.h};
        const bool on = i == *cur, off = (dim >> i) & 1;
        const float under = std::clamp((std::min(s.r(), q.r()) - std::max(s.x, q.x)) / q.w, 0.0f, 1.0f);
        if (!on && Over(q)) Slab(q, kHover);
        Text(t, q.cx(), q.cy(), Mix(off ? c::kText3 : c::kText2, c::kInk, under > 0.5f ? 1.0f : 0.0f), _(names[i]), kC, k < 1 ? w - pad * 2 : 0);
        if (!on && Clicked(q)) { *cur = i; changed = true; Sfx(PM_SFX_MOVE); }
        x += w + 4;
    }
    return changed;
}

}  // namespace pcui
