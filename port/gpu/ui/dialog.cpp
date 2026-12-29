/* What people say, what a scene's subtitles say, what there is to choose, and the battle's messages.  See hud.h. */
#include "hud.h"

#include "../menu/cfg.h"
#include "../pcui/app.h"
#include "../pcui/clear.h"
#include "../pcui/help_text.h"
#include "../pcui/icons.h"
#include "gpu_ipc.h"
#include "pm.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace xsgui {
using namespace pcui;

namespace {

constexpr float kPitch = 46;   // the lines of spoken text

/* [debug] text_log: what this frame drew, written as hud.c writes what the game's windows hold ("talk|name|line|..."),
   with its box and what of it did not fit: out of the screen ("cut") or over another one ("over") */
struct Logged { std::string text; R box; bool cut; };
std::vector<Logged> g_logged;
std::vector<std::string> g_log_was;
bool g_log_on;

std::string Plain(const char* s) {
    std::string t(s);
    for (char& c : t) if (c == '\n' || c == '|') c = ' ';
    return t;
}
void Note(const char* kind, const HudWin& w, bool named, const R& box, bool cut) {
    if (!g_log_on) return;
    std::string t = kind;
    if (named) t += "|" + Plain(w.name);
    for (int i = 0; i < w.n; ++i) t += "|" + Plain(w.line[i]);
    g_logged.push_back({t, box, cut || box.x < 0 || box.y < 0 || box.r() > ui.W || box.b() > 1080});
}
/* any of the lines wider than the room they were set in */
bool Over(const std::vector<std::string>& lines, Type t, float k, float room) {
    for (const std::string& s : lines) if (TextW(t, s.c_str()) * k > room + 1) return true;
    return false;
}

/* Comes up over 0.12 s, from `dy` units away; restores the opacity when it goes out of scope. */
struct Enter {
    float keep = ui.a, d;
    Enter(uint64_t key, float dy) {
        const float in = Smooth(float(Age(key) / 0.12));
        d = (1 - in) * dy;
        ui.a *= in;
    }
    ~Enter() { ui.a = keep; }
};

/* The size its lines fit the width in: the game broke them for its own font. */
Type Fits(const HudWin& w, float room) {
    for (int i = 0; i < w.n; ++i)
        if (TextW(kTalk, w.line[i]) > room) return kRow;
    return kTalk;
}

/* Whether the game broke before `next` on purpose: a list's item, a quote or a dash opens a line, a colon announces one */
bool Meant(const std::string& before, const char* next) {
    const unsigned char c = static_cast<unsigned char>(*next);
    if (before.empty() || !c || before.back() == ':') return true;
    if (c == '-' || c == '*' || c == '(' || c == '[' || c == '"' || c == '\'' || (c >= '0' && c <= '9')) return true;
    return c >= 0xe2 && std::strncmp(next, "\xe2\x80\x94", 3) && std::strncmp(next, "\xe2\x80\xa6", 3);    // other marks: a bullet, a quote; not a dash or an ellipsis that goes on
}

/* The game's lines at k times the size of kTalk in `room`.  As the game broke them while each fits; once one does not, the
   page is set anew: the game broke its lines for its own font, and kept, they leave a word or two alone on a line. */
std::vector<std::string> Lines(const HudWin& w, float k, float room) {
    std::vector<std::string> out, para;
    bool fits = true;
    for (int i = 0; i < w.n; ++i) fits = fits && TextW(kTalk, w.line[i]) * k <= room;
    for (int i = 0; i < w.n; ++i) {
        if (fits || para.empty() || Meant(para.back(), w.line[i])) para.emplace_back(w.line[i]);
        else if (*w.line[i]) para.back() += (para.back().back() == ' ' ? "" : " ") + std::string(w.line[i]);
    }
    for (const std::string& p : para)
        for (std::string& s : Wrap(kTalk, p.c_str(), room / k)) out.push_back(std::move(s));
    return out;
}

/* A dark band behind subtitles ([display] subtitle_backing): the text block with a margin */
void Backing(float tw, float y, float h) {
    if (xsgcfg::GetBool("display.subtitle_backing")) Round({(ui.W - tw) * 0.5f - 36, y - 10, tw + 72, h + 20}, IM_COL32(4, 7, 13, 170), 14);
}

/* What was said before, and whether pages turn by themselves: small, under the box. */
void TalkFoot(const R& r) {
    const bool on = xsgcfg::GetBool("game.text_auto");
    const float mid = r.b() + 22, wa = PromptW(PM_GLYPH_R1, _("Auto")), wl = PromptW(PM_GLYPH_L1, _("Log"));
    // TR: Auto turns the pages by itself (the name of the button's setting)
    PromptLabel(PM_GLYPH_R1, r.r() - wa, mid, _("Auto"), 0x0008, on);
    // TR: Log opens the message log (the button's name)
    PromptLabel(PM_GLYPH_L1, r.r() - wa - 8 - wl, mid, _("Log"), 0x0004);
}

/* top: at the window's head instead of its foot.  Returns the box. */
R Talk(const HudWin& w, int slot, bool top) {
    const Enter in(Key("talk", slot), top ? -12.0f : 12.0f);
    const float k = TextK(), bw = std::min(1180.0f, ui.W - 120);
    const std::vector<std::string> lines = k == 1 ? std::vector<std::string>() : Lines(w, k, bw - 96);
    // Wrapped lines run to the box's right edge: room under the last for the key that turns the page.
    const float bh = kPitch * k * float(std::max<size_t>(3, lines.size())) + (lines.empty() ? 50 : 72);
    const R r{(ui.W - bw) * 0.5f, (top ? 70 : 1080 - 66 - bh) + in.d, bw, bh};
    Said({r.x, r.y - 26, r.w, r.h + 26 + 44});     // with the name over it and the prompts under it
    Panel(r);
    Solid(r);
    if (w.name[0]) {
        const R n{r.x + 30, r.y - 25, TextW(kRowB, w.name) + 40, 46};
        const int id = MemberNamed(w.name);
        Fill(n, IM_COL32(30, 42, 66, 255), 9);
        GradH({n.x, n.y, n.w - 9, n.h}, Fade(id ? Tint(id) : c::kGold, id ? 0.55f : 0.16f), Fade(id ? Tint(id) : c::kGold, 0));
        Edge(n, 9);
        Fill({n.x, n.y, 5, n.h}, id ? Tint(id) : c::kGold);
        Text(kRowB, n.x + 20, n.cy(), c::kText, w.name);
    }
    if (k == 1) {               // the original's size: lines the game made too long for it in a smaller one
        const Type t = Fits(w, bw - 96);
        for (int i = 0; i < w.n; ++i) Text(t, r.x + 48, r.y + 27 + kPitch * (float(i) + 0.5f), c::kText, w.line[i]);
    }
    for (size_t i = 0; i < lines.size(); ++i) TextAt(kTalk, k, r.x + 48, r.y + 27 + kPitch * k * (float(i) + 0.5f), c::kText, lines[i].c_str());
    if (w.wait) Advance(r, hud.text->turn);
    TalkFoot(r);
    bool cut = Over(lines, kTalk, k, bw - 96);
    for (int i = 0; i < w.n && k == 1; ++i) cut = cut || TextW(Fits(w, bw - 96), w.line[i]) > bw - 96 + 1;
    Note("talk", w, true, {r.x, r.y - 26, r.w, r.h + 26}, cut);
    return r;
}

/* "Obtained Med Kit.": a card of the line's own width. */
R Found(const HudWin& w, int slot) {
    const Enter in(Key("found", slot), 12);
    const float k = TextK();
    const std::vector<std::string> lines = Lines(w, k, ui.W - 120 - 190);
    float tw = 0;
    for (const std::string& s : lines) tw = std::max(tw, TextW(kTalk, s.c_str()) * k);
    const float bw = std::max(tw + 190, 460.0f), bh = 44 + kPitch * k * float(lines.size());
    const R r{(ui.W - bw) * 0.5f, 1080 - 96 - bh + in.d, bw, bh};
    Said(r);
    Panel(r);
    Solid(r);
    Icon(kIcoM, ic::kPackage, r.x + 50, r.cy(), c::kText2);
    for (size_t i = 0; i < lines.size(); ++i) TextAt(kTalk, k, r.x + 88, r.y + 22 + kPitch * k * (float(i) + 0.5f), c::kText, lines[i].c_str());
    if (w.wait) Advance(r, hud.text->turn);
    Note("talk", w, true, r, Over(lines, kTalk, k, ui.W - 120 - 190));
    return r;
}

/* Subtitles: on the scene itself, against its foot (or its head, where the scene has them there). */
void Caption(const HudWin& w) {
    const bool top = w.y + w.h / 2 < 200;
    const float k = TextK();
    const std::vector<std::string> lines = Lines(w, k, ui.W - 2 * ui.scene - 160);     // within the scene's picture (a cutscene's shape)
    const float pitch = kPitch * k, h = pitch * float(lines.size()), y0 = top ? 60 : 1080 - 62 - h;
    float tw = 0;
    for (const std::string& s : lines) tw = std::max(tw, TextW(kTalk, s.c_str()) * k);
    if (w.framed) {
        const R r{(ui.W - tw) * 0.5f - 48, y0 - 20, tw + 96, h + 40};
        Said(r);
        Panel(r);
        Solid(r);
    } else {
        Said({(ui.W - tw) * 0.5f - 36, y0 - 10, tw + 72, h + 20});    // where the backing is, drawn or not
        Backing(tw, y0, h);
    }
    for (size_t i = 0; i < lines.size(); ++i) Lit(kTalk, ui.W * 0.5f, y0 + pitch * (float(i) + 0.5f), c::kText, lines[i].c_str(), kC, k);
    Note("caption", w, false, {(ui.W - tw) * 0.5f, y0, tw, h}, Over(lines, kTalk, k, ui.W - 2 * ui.scene - 160));
}

/* talk: the box somebody is speaking in, if there is one: the choice belongs to it.  At [display] text_size: a line too long
   for the screen wraps, and as many rows show as fit beside the talk (the rest scroll, after the cursor). */
void Choice(const HudChoice& m, const R* talk) {
    const Enter in(Key("choice", m.id), 12);
    const TextScale big(TextK());
    const float pad = 56 - LineH(kRow) / TextK(), pitch = LineH(kRow), ask = 40 * TextK();
    float w = 380;
    for (int i = 0; i < m.n; ++i) w = std::max(w, TextW(kRow, m.item[i]) + 76);
    for (int i = 0; i < m.nquery; ++i) w = std::max(w, TextW(kRow, m.query[i]) + 72);
    w = std::min(w, ui.W - 120);
    std::vector<std::string> query;
    for (int i = 0; i < m.nquery; ++i)
        for (std::string& l : Wrap(kRow, m.query[i], w - 72)) query.push_back(std::move(l));
    std::vector<std::vector<std::string>> item(size_t(std::max(m.n, 0)));
    std::vector<float> row(item.size());
    for (size_t i = 0; i < item.size(); ++i) item[i] = Wrap(kRow, m.item[i], w - 72), row[i] = pitch * float(item[i].size()) + pad;
    const float head = query.empty() ? 0 : float(query.size()) * ask + 22;
    const float room = (!talk ? 1080 - 96 : talk->y > 540 ? talk->y - 18 : 1080 - talk->b() - 18) - 60 - head - 24;
    // the rows round the cursor, as many as fit: nine at most, as before
    int first = std::clamp(m.sel, 0, std::max(0, m.n - 1)), end = std::min(first + 1, m.n);
    float used = m.n ? row[size_t(first)] : 0;
    for (bool down = true; end - first < std::min(m.n, 9); down = !down) {
        const bool can_down = end < m.n && used + row[size_t(end)] <= room, can_up = first > 0 && used + row[size_t(first - 1)] <= room;
        if (!can_down && !can_up) break;
        if ((down && can_down) || !can_up) used += row[size_t(end++)];
        else used += row[size_t(--first)];
    }
    const float h = head + used + 24;
    R r{(ui.W - w) * 0.5f, 1080 - 96 - h, w, h};     // at the foot: who is asked, and what about, stands in the middle
    if (talk) {
        r.x = std::clamp(talk->r() - w, 60.0f, ui.W - 60 - w);
        r.y = talk->y > 540 ? talk->y - h - 18 : talk->b() + 18;
    }
    r.y += in.d;
    Said(r);
    Panel(r);
    Solid(r);
    for (size_t i = 0; i < query.size(); ++i) Text(kRow, r.x + 36, r.y + 32 + float(i) * ask, c::kText2, query[i].c_str(), kL, w - 72);
    float y = r.y + 12 + head;
    for (int item_i = first; item_i < end; ++item_i) {
        const int i = item_i - first;
        const float come = In(Key("choice row", m.id, i), 0.15f, 0.03f * float(i)), keep = ui.a;
        ui.a *= come;
        const R q{r.x + 12 + (1 - come) * 24, y, w - 24, row[size_t(item_i)] - 4};
        const Look l = item_i == m.sel ? kFocus : Hovered(GPU_MOUSE_UI_CHOICE, item_i) ? kHover : kPlain;
        Slab(q, l);
        const std::vector<std::string>& lines = item[size_t(item_i)];
        for (size_t k = 0; k < lines.size(); ++k)
            Text(kRow, q.x + 24, q.cy() + (float(k) - float(lines.size() - 1) * 0.5f) * pitch, InkOf(l), lines[k].c_str(), kL, q.w - 48);
        Hot(q, GPU_MOUSE_UI_CHOICE, item_i);
        ui.a = keep;
        y += row[size_t(item_i)];
    }
    if (g_log_on) {
        std::string t = "choice";
        for (int i = 0; i < m.nquery; ++i) t += "|" + Plain(m.query[i]);
        for (int i = 0; i < m.n; ++i) t += "|" + Plain(m.item[i]);
        g_logged.push_back({t, r, r.y < 0 || r.b() > 1080});
    }
    if (first > 0) Icon(kIcoS, ic::kCaretUp, r.r() - 24, r.y + 14, c::kText2);
    if (end < m.n) Icon(kIcoS, ic::kCaretDown, r.r() - 24, r.b() - 14, c::kText2);
}

constexpr float kNoticeY = 184, kPagesY = 280;     // under the party, and under the target's plate too (battle.cpp)

/* A line on the scene for a moment: dark in its middle, gone at its ends. */
void Strip(const R& r, ImU32 edge) {
    const float half = r.w * 0.5f, soft = std::min(half, 260.0f);
    const ImU32 ink = IM_COL32(9, 14, 26, 232);
    for (int k = 0; k < 2; ++k) {
        const float x = k ? r.r() - soft : r.x;
        GradH({x, r.y, soft, r.h}, k ? ink : Fade(ink, 0), k ? Fade(ink, 0) : ink);
        for (float y : {r.y, r.b() - 2}) GradH({x, y, soft, 2}, k ? edge : Fade(edge, 0), k ? Fade(edge, 0) : edge);
    }
    Fill({r.x + soft, r.y, r.w - 2 * soft, r.h}, ink);
    for (float y : {r.y, r.b() - 2}) Fill({r.x + soft, y, r.w - 2 * soft, 2}, edge);
}

/* The heading of a chapter: "Normal Attack" */
void Chapter(const HudMessage& m) {
    const uint64_t key = Key("chapter", m.page);
    const float in = In(key, 0.35f), w = std::max(TextW(kTitle, m.title) + 420, 760.0f) * (0.6f + 0.4f * in), keep = ui.a;
    ui.a *= in;
    const R r{(ui.W - w) * 0.5f, kPagesY, w, 168};
    Strip(r, Fade(c::kGold, 0.9f));
    Solid(r);
    Text(kLabel, r.cx(), r.y + 38, c::kGold, _("Combat tutorial"), kC);
    Text(kTitle, r.cx(), r.y + 90 + (1 - in) * 14, c::kText, m.title, kC);
    const float pw = PromptPs2(PM_GLYPH_CIRCLE, 0, 0, 28, 0, false);
    if (m.wait) PromptPs2(PM_GLYPH_CIRCLE, r.cx() - pw * 0.5f, r.b() - 28 + (ui.motion ? float(std::sin(ui.t * 4.5)) * 2 : 0), 28, c::kText);
    ui.a = keep;
}

/* A page of the battle's tutorial, typed out as the game does.  Its text is apart already (battle_text.c): a title and a
   note, paragraphs, and lists whose rows have a tab between what is pressed and what it does. */
void Pages(const HudMessage& m) {
    if (!m.text[0]) { Chapter(m); return; }
    constexpr float k = 0.84f, pitch = 44, gap = 16;     // text a little smaller than what people say
    const Enter in(Key("pages"), -12);
    struct Line_ { std::string s; float keys, y; };     // keys < 0: a sentence; else what follows its tab begins there
    std::vector<Line_> lines;
    const float room = std::min(1000.0f, ui.W - 300);
    float keys = 0, wide = 460, y = 0;
    std::string left = m.text;
    for (size_t at = 0; at < left.size();) {             // the lists' first column
        const size_t end = std::min(left.find('\n', at), left.size()), tab = left.find('\t', at);
        if (tab < end) keys = std::max(keys, TextW(kTalk, left.substr(at, tab - at).c_str()) * k + 26);
        at = end + 1;
    }
    for (size_t at = 0; at < left.size();) {
        const size_t end = std::min(left.find('\n', at), left.size());
        const std::string one = left.substr(at, end - at);
        at = end + 1;
        if (one.empty()) { y += gap; continue; }
        const size_t tab = one.find('\t');
        if (tab != std::string::npos) {
            lines.push_back({one, keys, y});
            wide = std::max(wide, keys + TextW(kTalk, one.substr(tab + 1).c_str()) * k);
            y += pitch + 4;
            continue;
        }
        for (const std::string& w : WrapEven(kTalk, one.c_str(), room / k)) {
            lines.push_back({w, -1, y});
            wide = std::max(wide, TextW(kTalk, w.c_str()) * k);
            y += pitch;
        }
    }
    const bool titled = m.title[0] != 0;
    const float note = m.note[0] ? TextW(kLabel, m.note) + 26 : 0, head = titled ? 66.0f : 0;
    if (titled) wide = std::max(wide, TextW(kHead, m.title) + (note > 0 ? note + 30 : 0));
    const float w = Ease(Key("pages w"), wide + 88, 24), h = Ease(Key("pages h"), head + y + 52 + 34, 24);
    const R r{(ui.W - w) * 0.5f, kPagesY + in.d, w, h};
    Fill(r, IM_COL32(12, 18, 32, 240), 20);
    GradV({r.x, r.y, r.w, std::min(r.h * 0.5f, 120.0f)}, IM_COL32(96, 136, 214, 26), IM_COL32(96, 136, 214, 0));
    Edge(r, 20);
    Fill({r.x, r.y, 5, r.h}, c::kGold);
    Solid(r);
    const float turn = In(Key("page", m.page), 0.18f), keep = ui.a;
    ui.a *= turn;
    const float x = r.x + 44, top = r.y + 26 + head;
    PushClip(r);
    if (titled) {
        const float tw = Text(kHead, x, r.y + 46, c::kGold, m.title);
        if (note > 0) {
            const R q{x + tw + 18, r.y + 46 - 17, note, 34};
            Round(q, IM_COL32(255, 255, 255, 24), 7);
            Text(kLabel, q.cx(), q.cy(), c::kText, m.note, kC);
        }
        Line(x, r.y + 76, r.r() - 44, r.y + 76, c::kLine, 1.5f);
    }
    int shown = m.typed < 0 ? 1 << 30 : m.typed;
    for (const Line_& l : lines) {
        if (shown <= 0) break;
        std::string s = l.s;
        int n = 0;
        size_t q = 0;
        while (q < s.size() && n < shown) {   // whole characters
            do ++q;
            while (q < s.size() && (static_cast<unsigned char>(s[q]) & 0xc0) == 0x80);
            ++n;
        }
        shown -= n + 1;
        s.resize(q);
        const float mid = top + l.y + pitch * 0.5f;
        const size_t tab = s.find('\t');
        if (l.keys < 0) { TextAt(kTalk, k, x, mid, c::kText, s.c_str()); continue; }
        TextAt(kTalk, k, x, mid, c::kText, s.substr(0, tab).c_str());
        if (tab != std::string::npos) TextAt(kTalk, k, x + l.keys, mid, c::kText, s.c_str() + tab + 1);
    }
    PopClip();
    ui.a = keep;
    if (m.wait) Advance(r, m.turn);
}

/* A technique's name with its type and what it does; what somebody says in a battle; "On standby" */
void Notice(const HudMessage& m) {
    if (m.style == 2) { Chapter(m); return; }
    const float in = In(Key("notice", m.page), 0.2f), keep = ui.a;
    ui.a *= in;
    if (m.style == 1) {
        const auto lines = Wrap(kRow, m.text, 900);
        float w = std::max(320.0f, TextW(kLabel, m.title) + 80);
        for (auto& l : lines) w = std::max(w, TextW(kRow, l.c_str()) + 80);
        const R r{(ui.W - w) * 0.5f, kNoticeY - (1 - in) * 14, w, 62 + 38 * float(std::max<size_t>(lines.size(), 1))};
        Said(r);
        Fill(r, IM_COL32(12, 18, 32, 236), 16);
        Edge(r, 16);
        const int id = MemberNamed(m.title);
        Fill({r.x, r.y, 5, r.h}, id ? Tint(id) : c::kGold);
        Text(kLabel, r.x + 36, r.y + 28, c::kGold, m.title);
        for (size_t i = 0; i < lines.size(); ++i) Text(kRow, r.x + 36, r.y + 47 + 38 * (float(i) + 0.5f), c::kText, lines[i].c_str());
        ui.a = keep;
        return;
    }
    const auto lines = Wrap(kRow, m.text, 900);
    const float tw = m.title[0] ? TextW(kHead, m.title) : 0, nw = m.note[0] ? TextW(kLabel, m.note) + 26 : 0, row = tw + (nw > 0 ? nw + 18 : 0);
    float w = row;
    for (auto& l : lines) w = std::max(w, TextW(kRow, l.c_str()));
    const float h = 22 + (tw > 0 ? 50.0f : 0) + 38 * float(lines.size());
    const R r{(ui.W - (w + 420) * (0.7f + 0.3f * in)) * 0.5f, kNoticeY, (w + 420) * (0.7f + 0.3f * in), h};
    const bool ether = !std::strncmp(m.note, "Ether", 5), body = !std::strncmp(m.note, "Phys", 4);
    const ImU32 col = ether ? IM_COL32(244, 78, 112, 255) : body ? IM_COL32(84, 138, 255, 255) : c::kText2;      // as the commands' own
    Strip(r, col);
    Stands({(ui.W - w) * 0.5f - 60, r.y, w + 120, h});      // its ends thin out to nothing
    float y = r.y + 11;
    if (tw > 0) {
        const float x = r.cx() - row * 0.5f;
        Text(kHead, x, y + 25, c::kText, m.title);
        if (nw > 0) {
            const R q{x + tw + 18, y + 25 - 16, nw, 32};
            Round(q, Fade(col, 0.34f), 7);
            Text(kLabel, q.cx(), q.cy(), c::kText, m.note, kC);
        }
        y += 50;
    }
    for (size_t i = 0; i < lines.size(); ++i) Text(kRow, r.cx(), y + 38 * (float(i) + 0.5f), tw > 0 ? c::kText2 : c::kText, lines[i].c_str(), kC);
    ui.a = keep;
}

void Analysis(const HudMessage& m) {
    const Enter in(Key("analysis"), -10);
    const bool weak = m.weak[0] != 0;
    const R r{(ui.W - 700) * 0.5f, kPagesY + in.d, 700, weak ? 392.0f : 366.0f};
    Panel(r);
    Solid(r);
    R q = r.in(36, 28);
    Text(kHead, q.x, q.y + 18, c::kText, m.title, kL, 380);
    char b[32];
    std::snprintf(b, sizeof b, "/ %s", Group(m.hp_max).c_str());
    const float mw = Text(kMicro, q.r(), q.y + 22, c::kText3, b, kRt);
    Num(kNum, q.r() - mw - 8, q.y + 19, c::kText, m.hp);
    q.top(44);
    Bar(q.top(8, 18), Key("analysis", 1), float(m.hp), float(m.hp_max), c::kHp);
    auto row = [&](const char* name, const std::string& v) {
        const R l = q.top(40);
        Text(kLabel, l.x, l.cy(), c::kText3, name);
        Text(kRow, l.x + 170, l.cy(), v.empty() ? c::kText3 : c::kText, v.empty() ? _("Nothing") : v.c_str(), kL, l.w - 170);
    };
    row(_("Weak to"), m.weak);
    if (weak) Text(kMicro, q.x + 170, q.y - 6, c::kText2, _(help::kWeakLine), kL, q.w - 170), q.top(26);
    // TR: G is the unit of the money
    row(_("Experience"), TS("%s     %s G", Group(m.exp).c_str(), Group(m.money).c_str()));
    // TR: T, E and S are the first letters of the three point kinds the analysis lists; the figures follow them
    row(_("Points"), TS("T %s     E %s     S %s", Group(m.tpts).c_str(), Group(m.epts).c_str(), Group(m.spts).c_str()));
    row(_("Drops"), m.drop);
    row(_("Can be stolen"), m.steal);
    Advance(r);
}

}  // namespace

void TextLog(uint32_t frame) {
    std::vector<std::string> now, boxes;     // (a box sliding in is the same text)
    const bool faded = HudFade() >> 24 >= 64;   // menu.cpp mixes the HUD half or more into the game's screen fade
    for (size_t i = 0; i < g_logged.size(); ++i) {
        const Logged& l = g_logged[i];
        bool over = false;
        for (size_t j = 0; j < g_logged.size(); ++j)
            if (j != i) {
                const R& a = l.box;
                const R& b = g_logged[j].box;
                over = over || (a.x < b.r() && b.x < a.r() && a.y < b.b() && b.y < a.b());
            }
        char box[64];
        std::snprintf(box, sizeof box, "box=%.0f,%.0f,%.0f,%.0f/%.0f ", l.box.x, l.box.y, l.box.w, l.box.h, ui.W);
        now.push_back(std::string(l.cut ? "cut " : "") + (over ? "over " : "") + (faded ? "faded " : "") + l.text);
        boxes.push_back(box);
    }
    for (size_t i = 0; i < now.size(); ++i)
        if (std::find(g_log_was.begin(), g_log_was.end(), now[i]) == g_log_was.end())
            std::fprintf(stderr, "[text] ui %u + %s%s\n", frame, boxes[i].c_str(), now[i].c_str());
    for (const std::string& s : g_log_was)
        if (std::find(now.begin(), now.end(), s) == now.end()) std::fprintf(stderr, "[text] ui %u - %s\n", frame, s.c_str());
    g_log_was = std::move(now);
    g_logged.clear();
    g_log_on = xsgcfg::GetBool("debug.text_log");
}

void TextDraw() {
    const HudText& t = *hud.text;
    R box;
    bool have = false, foot = false;
    for (int i = 0; i < HUD_WINS; ++i) {
        const HudWin& w = t.win[i];
        if (w.kind == HUD_WIN_CAPTION) { Caption(w); continue; }
        if (!w.kind) continue;
        if (w.kind == HUD_WIN_ITEM) { box = Found(w, i); have = foot = true; continue; }
        // where the scene put it, as near as two places go; two people at once get one each
        bool top = w.y + w.h / 2 < 200;
        if (have && top != foot) top = !top;
        box = Talk(w, i, top);
        have = true;
        foot = !top;
    }
    if (t.choice.on && t.choice.n > 0) Choice(t.choice, have ? &box : nullptr);
}

void MessageDraw() {
    const HudMessage& m = *hud.message;
    if (m.kind == 1 && (m.text[0] || m.title[0])) Notice(m);
    else if (m.kind == 2) Pages(m);
    else if (m.kind == 3) Analysis(m);
}

}  // namespace xsgui
