/* The native PC UI's shell: input, the pages' frame, questions, and the pieces every page uses. */
#include "pcui.h"

#include "ach.h"
#include "aloud.h"
#include "app.h"
#include "color_safe.h"
#include "crash.h"
#include "menu_keys.h"
#include "osk.h"
#include "pad_setup.h"
#include "pause.h"

#include "../menu/cfg.h"
#include "../xsg_input.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

namespace xsgui {   // the large map (ui/minimap.cpp), for the preview's "map"
bool MapUp();
void MapOpen(bool on);
void PhotoPreview(const char* s);   // ui/photo.cpp: "photo..."
void InspectPreview(const char* s); // ui/inspect.cpp: "inspect..."
}  // namespace xsgui

namespace pcui {

int g_member;

namespace {

/* ------------------------------------------------------------- state */
struct PageDef { const char* name; void (*draw)(const R&); int top; };   // top: PM_TOP_* whose lock it has, -1 never
const PageDef kPageDef[kPages] = {
    {N_("Party"), PageParty, -1},         {N_("Items"), PageItems, PM_TOP_ITEMS},   {N_("Ether"), PageEther, PM_TOP_ETHER},
    {N_("Techs"), PageTech, PM_TOP_TECH}, {N_("Skills"), PageSkills, PM_TOP_SKILLS}, {N_("Equip"), PageEquip, PM_TOP_CHARS},
    {N_("A.G.W.S."), PageAgws, PM_TOP_AGWS}, {N_("U.M.N."), PageUmn, PM_TOP_UMN},   {N_("Progress"), PageProgress, -1},
    {N_("Map"), PageMap, -1},             {N_("Log"), PageLog, -1},             {N_("Saves"), PageSave, -1},
    {N_("System"), PageSystem, -1},      {N_("Help"), PageHelp, -1},
};

struct {
    bool on = false;
    uint32_t opened = 0;
    double t = 0;              // when it opened
    int page = kPgParty;       // kept between openings
    double page_t = -10;
    int dir = 0;               // the way the page came in
    bool entered = false;
    bool back = false;         // pressed, and nobody has taken it yet
    bool closing = false;
} g_app;

/* The system screen over the game, or over another menu, which waits as it is */
struct {
    bool wanted = false, on = false;
    double t = 0;
} g_sys;
bool g_away;

/* A question over the page */
struct Question {
    enum Kind { kNone, kYes, kCount, kText, kChoice } kind = kNone;
    std::string title, text, yes, verb = C_("verb", "Save");
    bool danger = false, secret = false;   // secret: a password, shown as dots and wiped when the question closes
    bool osk = false;          // a text field typed with the gamepad: letters to choose under it (osk.h)
    int sel = 0, n = 1, max = 1, max_bytes = 0;
    uint32_t dim = 0;
    std::vector<std::string> choices;
    std::function<void()> on_yes;
    std::function<void(int)> on_count;
    std::function<void(const std::string&)> on_text;
    std::function<std::string(int)> total;
    double t = 0;
};
Question g_q, g_q_under;       // the other menu's, while the system screen is over it

/* ------------------------------------------------------------- input */
Nav g_next;                    // collected since the last frame
Device g_device = kKeyboard;
uint32_t g_pad_prev, g_pad_mute;   // mute: held since before the menu opened
struct Repeat { bool down = false; double since = 0, last = 0; } g_rep[kBtns];
bool g_down[2][kBtns];         // held: [0] keyboard, [1] gamepad
ImVec2 g_mouse{-1, -1};        // ImGui pixels
float g_scale = 1;             // pixels per unit, last frame

void Press(Btn b, Device d) {
    g_next.hit[b] = true;
    g_device = d;
}
void SetDown(int src, Btn b, bool down, Device d) {
    if (down && !g_down[src][b]) Press(b, d);
    g_down[src][b] = down;
}

/* A direction held: again after 0.36 s, then 14 times a second. */
void Repeats(double t) {
    for (Btn b : {kUp, kDown, kLeft, kRight, kPrev, kNext}) {
        Repeat& r = g_rep[b];
        const bool down = g_down[0][b] || g_down[1][b];
        if (!down) { r.down = false; continue; }
        if (!r.down) { r.down = true; r.since = r.last = t; continue; }
        if (t - r.since > 0.36 && t - r.last > 1 / 14.0 && b != kPrev && b != kNext) { g_next.hit[b] = true; r.last = t; }
    }
}

bool TextOpen() { return g_q.kind == Question::kText; }

void InputReset() {
    g_next = Nav();
    std::memset(g_down, 0, sizeof g_down);
    g_pad_prev = ~0u;          // buttons held now count once released
}

void AppOpen(uint32_t opened, double now) {
    g_app.on = true;
    g_app.opened = opened;
    g_app.t = now;
    g_app.page_t = -10;
    g_app.entered = true;
    g_app.closing = false;
    g_q = Question();
    InputReset();
}

/* The game has opened the system screen, or closed it. */
void SysTurn(bool on, double now) {
    g_sys.on = on;
    g_sys.t = now;
    std::swap(g_q, g_q_under);
    g_app.closing = false;     // this screen's: the menu under it is still open
    if (on) g_q = Question(), g_app.entered = true;
    InputReset();
}

bool PageLocked(int page) {
    const int row = kPageDef[page].top;
    return row >= 0 && S().options.top[row].locked;
}

void Turn(int to, int dir) {
    if (to == g_app.page) return;
    if (PageLocked(to)) { Toast(S().options.top[kPageDef[to].top].why, true); return; }
    g_app.page = to;
    g_app.page_t = ui.t;
    g_app.dir = dir;
    g_app.entered = true;
    Sfx(PM_SFX_MOVE);
}
void Step(int dir) {
    int p = g_app.page;
    do p = (p + dir + kPages) % kPages;
    while (PageLocked(p) && p != g_app.page);
    Turn(p, dir);
}

/* ------------------------------------------------------------- the frame around a page */
void Header() {
    const float x0 = ui.page.x, mid = 66;
    // the tabs, between the two shoulder buttons
    float w[kPages], sum = 0;
    for (int i = 0; i < kPages; ++i) sum += w[i] = TextW(kLabel, _(kPageDef[i].name));
    const std::string money = Group(S().items.money);
    const float info = TextW(kNum, money.c_str()) + TextW(kNum, "00:00:00") + 100;
    const bool wide = ui.page.w > sum + float(kPages) * 30 + 110 + info;
    const float room = ui.page.w - 110 - (wide ? info : 0), pad = std::clamp((room - sum) / float(kPages) * 0.5f, 7.0f, 21.0f);
    // a language's long names that do not fit even so: each its share, its name fitted to it (Text: a little smaller, then cut)
    const float fit = room - float(kPages) * pad * 2 < sum ? (room - float(kPages) * pad * 2) / sum : 1;
    if (fit < 1) for (float& one : w) one *= fit;
    // the room of a pad's shoulder picture, the widest of the usual ones: the tabs stay put when the device changes
    float x = x0 + std::max(Prompt(kPrev, x0, mid, 25), 25 * 1.12f) + 8;
    R under;                   // the line under the open one: it slides along
    for (int i = 0; i < kPages; ++i) {
        const R r{x, mid - 27, w[i] + pad * 2, 54};
        const bool on = i == g_app.page, locked = PageLocked(i);
        if (Over(r) && !on) Fill(r, IM_COL32(255, 255, 255, 16));
        Text(kLabel, r.cx(), mid, on ? c::kGold : locked ? c::kText3 : Over(r) ? c::kText : c::kText2, _(kPageDef[i].name), kC, fit < 1 ? w[i] : 0);
        if (i == kPgUmn && S().umn.unread > 0 && !locked) {     // something to read
            const float beat = ui.motion ? float(std::fmod(ui.t * 0.8, 1.0)) : 0;
            Disc(r.r() - pad + 7, mid - 11, 4, c::kGold);
            Ring(r.r() - pad + 7, mid - 11, 4 + 9 * beat, Fade(c::kGold, 1 - beat), 1.5f);
        }
        if (on) under = {r.x + pad, 0, w[i], 0};
        if (Clicked(r)) Turn(i, i > g_app.page ? 1 : -1);
        x += r.w;
    }
    Prompt(kNext, x + 8, mid, 25);
    Line(x0, 98, ui.page.r(), 98, c::kLine, 1.5f);
    const float ux = Ease(Key("tab x"), under.x, 26), uw = Ease(Key("tab w"), under.w, 26);
    GradV({ux - 8, 58, uw + 16, 40}, Fade(c::kGold, 0), Fade(c::kGold, 0.13f));
    Fill({ux, 95, uw, 4}, c::kGold);
    if (wide) {
        float r = ui.page.r();
        Text(kMicro, r, mid + 3, c::kText3, "G", kRt);
        r -= 18;
        // spending and earning: the figure runs to what there is now
        const int have = S().items.money, shown = have > 16000000 ? have : int(std::lround(Ease(Key("money"), float(have), 9)));
        Num(kNum, r, mid, shown == have ? c::kText : shown < have ? c::kUp : c::kDown, shown);
        r -= TextW(kNum, money.c_str()) + 34;
        char t[16];
        const int sec = S().options.play_seconds;
        std::snprintf(t, sizeof t, "%02d:%02d:%02d", sec / 3600, sec / 60 % 60, sec % 60);
        const float cell = TextW(kNum, "0");   // the clock ticks without moving
        for (int i = 7; i >= 0; --i) {
            const char one[2] = {t[i], 0};
            const float cw = one[0] == ':' ? cell * 0.55f : cell;
            Text(kNum, r - cw * 0.5f, mid, c::kText2, one, kC);
            r -= cw;
        }
        Icon(kIcoS, ic::kClock, r - 18, mid, c::kText3);
    }
}

/* Over the game: what stands still, where, and since when it is played */
void SysHeader() {
    const bool game = S().core.arg != 0;
    Text(kHead, ui.page.x, 66, c::kText, SysTitle());
    Line(ui.page.x, 98, ui.page.r(), 98, c::kLine, 1.5f);
    if (!game) return;
    const PmOptions& o = S().options;
    const std::string t = Clock(o.play_seconds);
    const float w = Text(kNum, ui.page.r(), 66, c::kText2, t.c_str(), kRt);
    Icon(kIcoS, ic::kClock, ui.page.r() - w - 20, 66, c::kText3);
    if (o.area[0]) {
        std::string at = o.area;
        if (o.place[0]) at += xsg_lang_sep() + std::string(o.place);
        const float x = ui.page.r() - w - 70, aw = Text(kLabel, x, 66, c::kText2, at.c_str(), kRt);
        Icon(kIcoS, ic::kMapPin, x - aw - 20, 66, c::kText3);
    }
}

/* The window is in the background: the game stands still behind this */
void AwayDraw() {
    const float w = TextW(kHead, _("Paused")) + 130;
    const R r{(ui.W - w) * 0.5f, ui.H * 0.5f - 44, w, 88};
    Fill(r, IM_COL32(12, 18, 31, 236), 18);
    Icon(kIcoM, ic::kPause, r.x + 48, r.cy(), c::kText2);
    Text(kHead, r.x + 84, r.cy(), c::kText, _("Paused"));
}

void Footer(bool title) {
    const R bar{ui.page.x, 1008, ui.page.w, 44};
    float used = 0;                // the place, at the right: the hints come first, it gets what is left (at least a third)
    if (!title && S().options.area[0]) {
        std::string at = S().options.area;
        if (S().options.place[0]) at += xsg_lang_sep() + std::string(S().options.place);
        const float room = std::max(bar.w - HintsW() - 40, bar.w / 3);
        const float w = Text(kLabel, bar.r(), bar.cy(), c::kText2, at.c_str(), kRt, room);
        Icon(kIcoS, ic::kMapPin, bar.r() - w - 20, bar.cy(), c::kText3);
        used = w + 40;
    }
    HintsDraw({bar.x, bar.y, bar.w - used, bar.h});
}

/* ------------------------------------------------------------- questions */
void QuestionDraw() {
    Question& q = g_q;
    if (q.kind == Question::kNone) return;
    ui.block = false;          // this is what the input is for now
    AloudOver();
    static double told = -1;   // a question that opens: what it asks, before its buttons
    if (AloudOn() && told != q.t) {
        told = q.t;
        std::string ask = AloudJoin({q.title, q.text});
        // TR: read aloud as a question for a number opens: how many now, and the most there can be
        if (q.kind == Question::kCount) ask += ". " + TS("How many: %d, up to %d. Up and Down change it.", q.n, q.max) + (q.total ? " " + q.total(q.n) : "");
        // TR: read aloud as a question opens: its two buttons, e.g. "Overwrite or Cancel."
        if (q.kind == Question::kYes || q.kind == Question::kCount) ask = AloudJoin({ask, TS("%s or %s.", q.yes.c_str(), _("Cancel"))});
        if (q.kind == Question::kText) ask = AloudJoin({ask, TS("%s or %s.", q.verb.c_str(), _("Cancel"))});
        // TR: read aloud as a question opens: how many answers it offers
        if (q.kind == Question::kChoice) ask = AloudJoin({ask, TS("%d choices.", int(q.choices.size()))});
        AloudPage(ask);
    }
    if (q.kind == Question::kText && !q.osk && g_device == kPad) q.osk = true, OskOpen(q.yes);
    if (q.osk && g_device == kKeyboard) q.osk = false;     // the keyboard taken up: Enter is the field's again
    const float in = Smooth(float(ui.t - q.t) / 0.12f);
    Fill({0, 0, ui.W, ui.H}, IM_COL32(3, 6, 12, int(150 * in)));
    const float keep = ui.a;
    ui.a *= in;
    const float tw = std::max(TextW(kHead, q.title.c_str()), 460.0f);
    const float w = std::clamp(tw + 96, q.osk ? 840.0f : 640.0f, 980.0f);   // the letters' last row holds a button and a word a key
    const float body = q.text.empty() ? 0 : Para(kBody, 0, 0, w - 88, 0, q.text.c_str(), 99, false) + 18;
    float h = 44 + 48 + 14 + body;
    if (q.kind == Question::kYes) h += 72;
    else if (q.kind == Question::kCount) h += 192;
    else if (q.kind == Question::kText) h += 156 + (q.osk ? OskHeight() + 18 : 0);
    else h += float(q.choices.size()) * 58 - 8;
    h += 34;
    R r{(ui.W - w) * 0.5f, (ui.H - h) * 0.5f + (ui.motion ? (1 - in) * 20 : 0), w, h};
    const ImU32 edge = q.danger ? c::kWarn : c::kGold;
    Fill(r, IM_COL32(17, 25, 42, 252), 22);
    GradV({r.x, r.y, r.w, std::min(r.h * 0.6f, 150.0f)}, Fade(edge, 0.10f), Fade(edge, 0));
    Edge(r, 22);
    Fill({r.x, r.y, r.w * in, 4}, edge);       // drawn from the left as it opens
    R in_ = r.in(44, 34);
    Text(kHead, in_.x, in_.y + 22, c::kText, q.title.c_str(), kL, in_.w);
    in_.top(58);
    if (body > 0) { Para(kBody, in_.x, in_.y, in_.w, c::kText2, q.text.c_str()); in_.top(body); }

    auto close = [&] { Question done = std::move(q); q = Question(); return done; };
    const bool back = ui.nav.hit[kBack];
    R a, b;                    // the buttons: the one that does it, and Cancel
    const auto two = [&] { b = in_.top(56), a = b.left((b.w - 16) * 0.5f, 16); };
    switch (q.kind) {
    case Question::kYes: {
        in_.top(8);
        two();
        if (ui.nav.hit[kLeft] || ui.nav.hit[kRight]) q.sel ^= 1, Sfx(PM_SFX_MOVE);
        const bool yes = Button(a, q.yes.c_str(), q.sel == 0), no = Button(b, _("Cancel"), q.sel == 1);
        if (yes) { Sfx(PM_SFX_OK); const Question d = close(); if (d.on_yes) d.on_yes(); }
        else if (no || back) { Sfx(PM_SFX_BACK); close(); }
        break;
    }
    case Question::kCount: {
        const int was = q.n;
        // the ends hold, no going round: one press too many at 1 must not buy the most the money allows
        if (ui.nav.hit[kUp] || ui.nav.hit[kRight]) q.n = std::min(q.max, q.n + 1);
        if (ui.nav.hit[kDown] || ui.nav.hit[kLeft]) q.n = std::max(1, q.n - 1);
        if (ui.nav.hit[kNext]) q.n = std::min(q.max, q.n + 10);
        if (ui.nav.hit[kPrev]) q.n = std::max(1, q.n - 10);
        if (ui.nav.wheel != 0) q.n = std::clamp(q.n + (ui.nav.wheel > 0 ? 1 : -1), 1, q.max);
        R row = in_.top(84);
        const R less{row.cx() - 150, row.y + 14, 56, 56}, more{row.cx() + 94, row.y + 14, 56, 56};
        if (Clicked(less)) q.n = std::max(1, q.n - 1);
        if (Clicked(more)) q.n = std::min(q.max, q.n + 1);
        for (const R* k : {&less, &more}) Fill(*k, Over(*k) ? c::kRaised : c::kWell, 9), Stroke(*k, c::kLine, 1.5f, 9);
        Icon(kIcoS, ic::kMinus, less.cx(), less.cy(), c::kText2);
        Icon(kIcoS, ic::kPlus, more.cx(), more.cy(), c::kText2);
        char num[16];
        std::snprintf(num, sizeof num, "%d", q.n);
        const float hop = q.n != was && ui.motion ? 1.0f : 0.0f;
        if (hop > 0) Again(Key("count"));
        const float land = In(Key("count"), 0.14f);
        TextAt(kTitle, 1 + 0.12f * (1 - land), row.cx(), row.cy(), c::kText, num, kC);
        char of[32];
        std::snprintf(of, sizeof of, "of %d", q.max);
        Text(kLabel, row.r(), row.cy(), c::kText3, of, kRt);
        Text(kNum, in_.cx(), in_.top(40).cy(), c::kGold, q.total ? q.total(q.n).c_str() : "", kC);
        if (q.n != was) Sfx(PM_SFX_MOVE), AloudNow(std::to_string(q.n) + (q.total ? ", " + q.total(q.n) : ""));
        in_.top(12);
        two();
        const bool ok = Button(a, q.yes.c_str(), true), no = Button(b, _("Cancel"), false);
        if (ok) { Sfx(PM_SFX_OK); const Question d = close(); if (d.on_count) d.on_count(d.n); }
        else if (no || back) { Sfx(PM_SFX_BACK); close(); }
        break;
    }
    case Question::kText: {
        const size_t had = q.yes.size();
        for (char ch : ui.nav.text)
            if (static_cast<unsigned char>(ch) >= 0x20 && int(q.yes.size()) < q.max_bytes) q.yes += ch;   // `yes` holds the field
        if (q.yes.size() > had && !q.secret) AloudNow(q.yes.substr(had));    // what is typed is said back
        if (ui.nav.backspace && !q.yes.empty()) {
            do {
                const bool cont = (static_cast<unsigned char>(q.yes.back()) & 0xc0) == 0x80;
                q.yes.pop_back();
                if (!cont) break;
            } while (!q.yes.empty());
        }
        const R f = in_.top(60, 18);
        Fill(f, c::kWell, 9);
        Stroke(f, c::kGold, 2, 9);
        std::string dots;
        if (q.secret)
            for (char ch : q.yes)
                if ((static_cast<unsigned char>(ch) & 0xc0) != 0x80) dots += "\xe2\x80\xa2";
        const float w2 = Text(kRow, f.x + 20, f.cy(), c::kText, q.secret ? dots.c_str() : q.yes.c_str(), kL, f.w - 44);
        if (std::fmod(ui.t, 1.0) < 0.55) Fill({f.x + 22 + w2, f.y + 14, 2, f.h - 28}, c::kGold);
        const bool typed = q.osk && Osk(in_.top(OskHeight(), 18), q.yes, q.max_bytes);
        two();
        const bool ok = Button(a, q.verb.c_str(), !q.osk) || typed, no = Button(b, _("Cancel"), false);
        const auto forget = [](Question& d) { if (d.secret) std::fill(d.yes.begin(), d.yes.end(), '\0'); };
        if (ok) { Sfx(PM_SFX_OK); Question d = close(); if (d.on_text) d.on_text(d.yes); forget(d); }
        else if (no || back) { Sfx(PM_SFX_BACK); Question d = close(); forget(d); }
        break;
    }
    default: {
        const int n = int(q.choices.size());
        if (ui.nav.hit[kUp]) q.sel = (q.sel + n - 1) % n, Sfx(PM_SFX_MOVE);
        if (ui.nav.hit[kDown]) q.sel = (q.sel + 1) % n, Sfx(PM_SFX_MOVE);
        int act = ui.nav.hit[kOk] ? q.sel : -1;
        for (int i = 0; i < n; ++i) {
            const R row = in_.top(52, 6);
            if (Clicked(row)) act = q.sel = i;
            const bool can = !((q.dim >> i) & 1);
            const Look l = i == q.sel ? kFocus : Over(row) ? kHover : kPlain;
            Fill(row, c::kRaised, 9);
            Slab(row, l);
            if (i == q.sel) AloudList(i, n, row);
            Text(kRow, row.x + 20, row.cy(), InkOf(l, can), q.choices[size_t(i)].c_str(), kL, row.w - 40);
        }
        if (act >= 0 && !((q.dim >> act) & 1)) { Sfx(PM_SFX_OK); const Question d = close(); if (d.on_count) d.on_count(act); }
        else if (act >= 0) Sfx(PM_SFX_DENY);
        else if (back || (ui.nav.click && !Over(r))) { Sfx(PM_SFX_BACK); close(); }      // a click beside the list closes it
        break;
    }
    }
    ui.a = keep;
}

Question NewQuestion(Question::Kind k, const std::string& title) {
    Question q;
    q.kind = k;
    q.title = title;
    q.t = ui.t;
    Eat();                     // the press that asks is not the answer
    return q;
}

}  // namespace

/* ------------------------------------------------------------- for the pages */
bool Entered() { return g_app.entered; }
bool Back() {
    if (ui.block || !g_app.back) return false;
    g_app.back = false;
    Sfx(PM_SFX_BACK);
    return true;
}
void CloseMenu() {
    if (g_app.closing) return;
    if (g_sys.on) {            // the renderer holds it open, not the game
        g_sys.wanted = false;
        g_app.closing = true;
        return;
    }
    Send(Cmd{PM_CORE_CLOSE}, [](const PmReply& r) { if (r.code != PM_OK) g_app.closing = false; });
    g_app.closing = true;
}
void GoPage(PageId id) { Turn(id, id > g_app.page ? 1 : -1); }
void PressNext(Btn b) { g_next.hit[b] = true; }

const PmCharsMember* Member(int id) {
    static const PmCharsMember none = {};
    return id > 0 && id < PM_CHARS_MEMBERS ? &S().chars.member[id] : &none;
}
int Members(int* ids) {
    const PmChars& ch = S().chars;
    int n = 0;
    for (int i = 0; i < ch.n_order && i < PM_CHARS_MEMBERS && n < PM_CHARS; ++i) {
        const PmCharsMember* m = Member(ch.order[i]);
        if (m->id && !m->guest && !m->away) ids[n++] = m->id;
    }
    return n;
}

bool MemberColumn(const R& r) {
    int ids[PM_CHARS], n = Members(ids), cur = -1;
    for (int i = 0; i < n; ++i) if (ids[i] == g_member) cur = i;
    if (!n) return false;
    const int was = g_member;
    if (cur < 0) g_member = ids[cur = 0];
    if (Hit(kPrevSub)) g_member = ids[cur = (cur + n - 1) % n];
    if (Hit(kNextSub)) g_member = ids[cur = (cur + 1) % n];
    const float gap = 10, h = std::min((r.h - gap * float(n - 1)) / float(n), 150.0f);
    for (int i = 0; i < n; ++i) {
        const R q{r.x, r.y + float(i) * (h + gap), r.w, h};
        const bool on = ids[i] == g_member;
        if (Clicked(q)) g_member = ids[cur = i];
        const float come = In(Key("member", i), 0.22f, 0.03f * float(i)), keep = ui.a, near_ = Ease(Key("member near", ids[i]), on ? 1.0f : 0.0f, 15);
        ui.a *= come;
        const R k{q.x - (1 - come) * 26, q.y, q.w, q.h};
        Fill(k, on ? c::kRaised : c::kPanel);
        Face(ids[i], k, 0, Ease(Key("member dim", ids[i]), on ? 0.0f : Over(q) ? 0.25f : 0.5f, 16), 1 + 0.09f * near_);
        GradV({k.x, k.b() - 64, k.w, 64}, 0, IM_COL32(6, 10, 18, 225));
        Text(kLabel, k.x + 14 + 5 * near_, k.b() - 20, on ? c::kText : c::kText2, Member(ids[i])->name);
        ui.a = keep;
    }
    if (cur >= 0) {            // the mark at its side goes along
        const float y = Ease(Key("member mark"), r.y + float(cur) * (h + gap), 30);
        Fill({r.x, y, 5, h}, c::kGold);
        GradH({r.x + 5, y, 42, h}, Fade(c::kGold, 0.22f), Fade(c::kGold, 0));
    }
    if (g_member != was && was) Sfx(PM_SFX_MOVE);
    return g_member != was;
}

ImU32 Tint(int member) {
    switch (member) {
    case 1: return IM_COL32(52, 158, 158, 255);    // chaos
    case 2: return IM_COL32(62, 112, 204, 255);    // KOS-MOS
    case 3: return IM_COL32(178, 84, 62, 255);     // Shion
    case 5: return IM_COL32(116, 104, 170, 255);   // Ziggy
    case 6: return IM_COL32(204, 104, 146, 255);   // MOMO
    case 7: return IM_COL32(176, 48, 58, 255);     // Jr.
    default: return IM_COL32(92, 108, 132, 255);   // guests
    }
}

void FigureBlock(int member, const R& b, float slant, float cut, float h, float a) {
    const ImVec2 shape[5] = {{b.x + slant, b.y}, {b.r(), b.y}, {b.r(), b.b() - cut}, {b.r() - cut, b.b()}, {b.x, b.b()}};
    Poly(shape, 5, Mix(c::kInk, Tint(member), 0.25f + 0.45f * a));
    const Picture p = Portrait(member);
    const float w = h * 64 / 93;
    const int v = int(110 + 145 * a);
    // the face in the middle of the block; the picture always reaches its right side
    const float x = std::max(b.cx() - w * 0.55f, b.r() - w);
    ImagePoly(p.tex, shape, 5, {x, b.b() - h, w, h}, IM_COL32(v, v, v, 255));
}

bool AnybodyHurt() {
    const PmItems& st = S().items;
    for (int i = 0; i < st.party_count; ++i) if (st.party[i].hp * 10 < st.party[i].hp_max * 9) return true;
    return false;
}

void HealParty() {
    Cmd plan{PM_ITEMS_HEAL};
    plan.arg[0] = 1;
    Send(plan, [](const PmReply& r) {
        if (r.code != PM_OK) return;       // it has said why
        // TR: %s: the items, "Med Kit x2, Revive"
        const std::string with = r.val[2] ? TS("Uses %s. That is all there is: somebody stays hurt.", r.msg) : TS("Uses %s.", r.msg);
        AskYes(_("Heal the party?"), with, _("Heal"), [] {
            Send(Cmd{PM_ITEMS_HEAL}, [](const PmReply& d) {
                if (d.code != PM_OK) return;
                Sfx(PM_SFX_OK);
                Toast(TS("Used %s.", d.msg).c_str(), false);
            });
        });
    });
}

void Face(int member, const R& r, float cut, float dim, float zoom) {
    Fill(r, Mix(c::kInk, Tint(member), 0.18f + 0.42f * (1 - dim)), cut);
    const Picture p = Portrait(member);
    if (!p.tex) { Icon(kIcoM, ic::kUser, r.cx(), r.cy(), c::kText3); return; }
    // the head: a band across the picture with the eyes (36 down in all of them) a little above its middle
    const float pw = 64, ph = 93, want = r.w / r.h;
    float w = pw, h = w / want;
    if (h > ph) { h = ph; w = h * want; }
    w /= zoom, h /= zoom;
    const float y = std::clamp(36 - h * 0.42f, 0.0f, ph - h);
    const float x = (pw - w) * 0.5f;
    const int g = int(255 * (1 - dim));
    Image(p.tex, r, {x / pw, y / ph}, {(x + w) / pw, std::min(1.0f, (y + h) / ph)}, IM_COL32(g, g, g, 255), cut);
}

void Figure(int member, const R& r, float a) {
    const Picture p = Portrait(member);
    if (!p.tex) return;
    const float w = r.h * p.w / p.h;
    ImageFade(p.tex, {r.r() - w, r.y, w, r.h}, 0.5f, IM_COL32(255, 255, 255, int(255 * a)));
}

void HpEp(const R& r, int key, int hp, int hp_max, int ep, int ep_max, float ghp, float gep, bool compact) {
    const int rows = ep_max ? 2 : 1;
    const float row = r.h / float(rows);
    const Type big = compact ? kLabel : kNum;
    // A small card's figure, larger, would reach its bar, and the second row's the first's bar: its capitals (17.5 units at
    // size 1) and 12 units of bar and gaps fit a row
    const TextRoom fit(compact ? std::clamp((row - 12) / 17.5f, 1.0f, 1.25f) : 1.5f);
    for (int i = 0; i < rows; ++i) {
        const float y = r.y + float(i) * row, mid = y + (compact ? 20.75f - Step(kLabel, kLabel, 8.75f) : 17);   // its foot over the bar
        const int v = i ? ep : hp, mx = i ? ep_max : hp_max;
        const float gh = i ? gep : ghp;
        const bool low = !i && hp * 4 <= hp_max && hp_max;
        const ImU32 col = i ? c::kEp : low ? c::kWarn : c::kHp;
        const float lw = Text(kMicro, r.x, mid + 2, c::kText2, i ? "EP" : "HP");
        if (low && safe::On()) Icon(kIcoS, ic::kWarning, r.x + lw + 15, mid + 2, c::kWarn);   // the bar's red, as a sign (as in a fight)
        char m[24];
        std::snprintf(m, sizeof m, "/ %s", Group(mx).c_str());
        const float mw = Text(kMicro, r.r(), mid + (compact ? 1 : 3), c::kText3, m, kRt);
        const int shown = gh >= 0 ? int(gh + 0.5f) : v;
        Num(big, r.r() - mw - 7, mid, gh >= 0 && shown != v ? (shown > v ? c::kUp : c::kDown) : c::kText, shown);
        Bar({r.x, y + (compact ? 25 : 35), r.w, compact ? 5.0f : 7.0f}, Key("hpep", key, i), float(v), float(mx), col, gh);
    }
}

const char* CatIcon(int packed) {
    switch (PM_CAT_OF(packed)) {
    case PM_CAT_ITEM: return ic::kFirstAidKit;
    case PM_CAT_KEY: return ic::kKey;
    case PM_CAT_WEAPON: return ic::kSword;
    case PM_CAT_AMMO: return ic::kCrosshair;
    case PM_CAT_ACC: return ic::kShield;
    case PM_CAT_AGWS: return ic::kRobot;
    case PM_CAT_FRAME: return ic::kHexagon;
    case PM_CAT_ENGINE: return ic::kEngine;
    default: return ic::kCards;
    }
}

const char* LookIcon(int look, int packed) {
    switch (look) {
    case PM_LOOK_HEAL: return ic::kFirstAidKit;
    case PM_LOOK_EP: return ic::kDrop;
    case PM_LOOK_HEAL_EP: return ic::kSparkle;
    case PM_LOOK_POINTS: return ic::kStar;
    case PM_LOOK_REPAIR: return ic::kWrench;
    case PM_LOOK_BATTLE: return ic::kLightning;
    case PM_LOOK_THING: return ic::kPackage;
    case PM_LOOK_BODY: return ic::kTShirt;
    case PM_LOOK_HEAD: return ic::kBaseballCap;
    case PM_LOOK_TRINKET: return ic::kDiamond;
    case PM_LOOK_PART: return ic::kShield;
    default: return CatIcon(packed);
    }
}

const char* ItemIcon(const PmItem& it) {
    if (PM_CAT_OF(it.packed) == PM_CAT_ACC && it.chars)
        return it.kind == PM_ACC_BODY ? ic::kTShirt : it.kind == PM_ACC_HEAD ? ic::kBaseballCap : ic::kDiamond;
    if (PM_CAT_OF(it.packed) == PM_CAT_ACC) return ic::kShield;
    if (PM_CAT_OF(it.packed) == PM_CAT_KEY)
        return it.flags & PM_ITEM_SEGMENT ? ic::kFolderOpen : it.flags & PM_ITEM_MINIGAME ? ic::kPokerChip : ic::kKey;
    if (PM_CAT_OF(it.packed) != PM_CAT_ITEM) return CatIcon(it.packed);
    const auto& g = it.gives;
    if (it.use == PM_USE_AGWS) return ic::kWrench;
    if (g.tpts || g.epts || g.spts || g.skill_level) return ic::kStar;
    if (g.ep && (g.hp || g.hp_pct)) return ic::kSparkle;
    if (g.ep) return ic::kDrop;
    if (g.hp || g.hp_pct) return ic::kFirstAidKit;
    return it.flags & PM_ITEM_BATTLE ? ic::kLightning : ic::kPackage;
}

int TargetGrid(const R& r, const Target* t, int n, int* sel, bool all, bool agws, bool clickable) {
    if (!n) return -1;
    const float gap = 10;
    const int cols = 2, rows = (n + 1) / 2;
    const float w = (r.w - gap) / 2, h = std::min((r.h - gap * float(rows - 1)) / float(rows), 104.0f);
    const bool focus = *sel >= 0;
    if (focus && !all) {
        const int was = *sel = std::min(*sel, n - 1);
        if (Hit(kLeft) && (*sel & 1)) --*sel;
        if (Hit(kRight) && !(*sel & 1) && *sel + 1 < n) ++*sel;
        if (Hit(kUp) && *sel >= cols) *sel -= cols;
        if (Hit(kDown) && *sel + cols < n) *sel += cols;
        if (*sel != was) Sfx(PM_SFX_MOVE);
    }
    int act = focus && Hit(kOk) ? *sel : -1;
    for (int i = 0; i < n; ++i) {
        const Target& m = t[i];
        const R q{r.x + float(i % cols) * (w + gap), r.y + float(i / cols) * (h + gap), w, h};
        if (clickable && Clicked(q)) {     // the first click shows what it would do
            if (focus && (all || i == *sel)) act = i;
            else *sel = i, Sfx(PM_SFX_MOVE);
        }
        const bool on = focus && (all || i == *sel);
        Fill(q, on || (clickable && Over(q)) ? c::kRaised : Fade(c::kRaised, 0.6f), 12);
        const R f{q.x, q.y, q.h * (agws ? 1.2f : 0.92f), q.h};
        if (agws) Image(AgwsPicture(m.id).tex, f, {0.06f, 0}, {0.94f, 1}, m.can ? IM_COL32_WHITE : IM_COL32(120, 120, 120, 255));
        else Face(m.id, f, 0, m.can ? 0 : 0.5f);
        const float x = f.r() + 14, tw = q.r() - x - 16;
        Text(kLabel, x, q.y + 19, m.can ? c::kText : c::kText3, m.name, kL, tw);
        if (m.ep_max) {
            HpEp({x, q.y + 32, tw, q.h - 34}, m.id, m.hp, m.hp_max, m.ep, m.ep_max, m.hp_after, m.ep_after, true);
        } else {
            char mx[24];
            std::snprintf(mx, sizeof mx, "/ %s", Group(m.hp_max).c_str());
            const float mw = Text(kMicro, q.r() - 16, q.y + 52, c::kText3, mx, kRt);
            const bool up = m.hp_after > float(m.hp);
            Num(kLabel, q.r() - 22 - mw, q.y + 51, up ? c::kUp : c::kText, up ? int(m.hp_after) : m.hp);
            Bar({x, q.y + 68, tw, 5}, Key("agwshp", m.id), float(m.hp), float(m.hp_max), c::kHp, m.hp_after);
        }
        if (on && all) Stroke(q.in(-2), c::kGold, 3, 13);
    }
    if (focus && !all) Frame("target", {r.x + float(*sel % cols) * (w + gap), r.y + float(*sel / cols) * (h + gap), w, h}, 12);
    return act;
}

bool Views(const R& r, const char* const* names, int n, int* cur) {
    const int was = *cur;
    if (Hit(kAlt2)) *cur = (*cur + 1) % n, Sfx(PM_SFX_MOVE);
    Tabs(r, names, n, cur, kLabel, 18);
    Prompt(kAlt2, TabsEnd() + 6, r.cy(), 24);
    return *cur != was;
}

float Chip(float x, float y, const char* s, ImU32 ground, ImU32 ink) {
    const float w = TextW(kMicro, s) + 18;
    Fill({x, y, w, 25}, ground, 6);
    Text(kMicro, x + 9, y + 13, ink, s);
    return w;
}

void Pips(float right, float cy, int n, int max, ImU32 on, float size) {
    for (int i = 0; i < max; ++i) {
        const R q{right - float(max - i) * (size + 4) + 4, cy - size * 0.5f, size, size};
        Fill(q, i < n ? on : c::kWell);
        if (i >= n) Stroke(q, c::kLine, 1);
    }
}

// TR: read aloud: a figure now, and what it would become ("50 to 62": a stat with other equipment)
std::string AloudChange(int now, int after) { return TS("%s to %s", Group(now).c_str(), Group(after).c_str()); }
void StatRow(const R& r, const char* name, int now, int after, Look l) {
    Slab(r, l);
    Text(kLabel, r.x + 14, r.cy(), Ink2Of(l), name);
    const ImU32 up = l == kFocus ? c::kInk : c::kUp, down = l == kFocus ? c::kInk : c::kDown;
    if (after != now) {
        {
            const AloudHush figures;   // said as one: "50 to 62"
            Num(kNum, r.r() - 14, r.cy(), after > now ? up : down, after);
            Num(kNum, r.r() - 122, r.cy(), Ink2Of(l), now);
        }
        AloudText({r.r() - 100, r.cy() - 4, 1, 8}, AloudChange(now, after).c_str());
        Icon(kIcoS, ic::kArrowRight, r.r() - 100, r.cy(), l == kFocus ? c::kInk : c::kText3);
    } else {
        Num(kNum, r.r() - 14, r.cy(), InkOf(l == kCurrent ? kPlain : l), now);
    }
}

void Heading(float x, float y, const char* s, float w, float maxw) {
    Fill({x, y - 8, 3, 16}, c::kGold);          // a small mark, so that heads read as heads
    x += 12, w = w > 0 ? w - 12 : w;
    const float tw = Text(kLabel, x, y, c::kText2, s, kL, maxw > 12 ? maxw - 12 : 0);
    if (w > 0) Line(x + tw + 14, y, x + w, y, c::kLine, 1.5f);
}

void Empty(const R& r, const char* icon, const char* s) {
    Icon(kIcoL, icon, r.cx(), r.cy() - 40, IM_COL32(112, 127, 155, 110));
    AloudStandIn(r);
    if (TextW(kRow, s) <= r.w - 40) Text(kRow, r.cx(), r.cy() + 28, c::kText3, s, kC);
    else Para(kRow, r.x + 20, r.cy() + 28 - LineH(kRow) * 0.5f, r.w - 40, c::kText3, s, 3, true, true);   // a longer one wraps
}

void FaceRow(float x, float cy, float size, uint32_t mask, uint32_t strong) {
    int ids[PM_CHARS];
    const int n = Members(ids);
    for (int i = 0; i < n; ++i) {
        const bool on = (mask >> ids[i]) & 1;
        const R r{x + float(i) * (size + 6), cy - size * 0.5f, size, size};
        Fill(r, c::kWell);
        Face(ids[i], r, 0, on ? 0 : 0.78f);
        if ((strong >> ids[i]) & 1) Fill({r.x, r.b() - 3, r.w, 3}, c::kGold);
    }
}

std::string Clock(int s) {
    char b[24];
    std::snprintf(b, sizeof b, "%02d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    return b;
}

void AskYes(const std::string& title, const std::string& text, const std::string& yes, std::function<void()> fn, bool danger) {
    Question q = NewQuestion(Question::kYes, title);
    q.text = text;
    q.yes = yes;
    q.on_yes = std::move(fn);
    q.danger = danger;
    q.sel = danger ? 1 : 0;
    g_q = std::move(q);
}
void AskCount(const std::string& title, const std::string& verb, int max, std::function<std::string(int)> total, std::function<void(int)> fn) {
    Question q = NewQuestion(Question::kCount, title);
    q.yes = verb;
    q.max = std::max(1, max);
    q.total = std::move(total);
    q.on_count = std::move(fn);
    g_q = std::move(q);
}
void AskText(const std::string& title, const std::string& text, int max_bytes, std::function<void(const std::string&)> fn) {
    Question q = NewQuestion(Question::kText, title);
    q.yes = text;
    q.max_bytes = max_bytes;
    q.on_text = std::move(fn);
    g_q = std::move(q);
}
void AskField(const std::string& title, const std::string& text, const std::string& verb, bool secret, int max_bytes,
              std::function<void(const std::string&)> fn) {
    Question q = NewQuestion(Question::kText, title);
    q.text = text;
    q.verb = verb;
    q.secret = secret;
    q.max_bytes = max_bytes;
    q.yes.reserve(size_t(max_bytes) + 1);   // typing never moves a password to another place in memory
    q.on_text = std::move(fn);
    g_q = std::move(q);
}
void AskChoice(const std::string& title, const std::vector<std::string>& choices, std::function<void(int)> fn, int first, uint32_t dim,
               const std::string& text) {
    if (choices.empty()) return;
    Question q = NewQuestion(Question::kChoice, title);
    q.text = text;
    q.choices = choices;
    q.sel = std::clamp(first, 0, int(choices.size()) - 1);
    q.dim = dim;
    q.on_count = std::move(fn);
    g_q = std::move(q);
}

/* ------------------------------------------------------------- from the window */
void Init(void* shm_base) { LinkInit(shm_base); AchNetInit(shm_base); }

bool Poll() {
    const bool open = LinkFrame();
    if (!open && g_app.on) g_app.on = false, ToastClear(), ArtClosed();   // what it said was about the menu
    if (!open && g_sys.on) SysTurn(false, ui.t);
    return open;
}
bool Active() { return g_app.on || S().core.screen != PM_SCREEN_NONE; }

#ifdef XSG_GPU_SDL
bool Event(const SDL_Event& e) {
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        const bool down = e.type == SDL_EVENT_KEY_DOWN;
        if (down && e.key.repeat && !(TextOpen() && e.key.scancode == SDL_SCANCODE_BACKSPACE)) return true;
        if (BindKey(int(e.key.scancode), down)) return true;
        if (TextOpen()) {   // letters are the field's
            if (down) g_device = kKeyboard;
            if (down && e.key.scancode == SDL_SCANCODE_BACKSPACE) g_next.backspace = true;
            if (e.key.scancode != SDL_SCANCODE_RETURN && e.key.scancode != SDL_SCANCODE_KP_ENTER && e.key.scancode != SDL_SCANCODE_ESCAPE) return true;
        }
        if (const int b = MenuKey(int(e.key.scancode)); b >= 0) SetDown(0, Btn(b), down, kKeyboard);
        else if (down && e.key.scancode == SDL_SCANCODE_H) g_device = kKeyboard, AloudHints();   // the hints read aloud ([audio] read_aloud)
        return true;
    }
    case SDL_EVENT_TEXT_INPUT:
        if (TextOpen() && e.text.text) g_next.text += e.text.text;
        return true;
    case SDL_EVENT_DROP_FILE:
        if (e.drop.data) SaveDrop(e.drop.data);
        return true;
    case SDL_EVENT_MOUSE_MOTION:
        if (std::fabs(e.motion.x - g_mouse.x) + std::fabs(e.motion.y - g_mouse.y) >= 1.0f) g_device = kMouse;
        g_mouse = {e.motion.x, e.motion.y};
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        g_mouse = {e.button.x, e.button.y};
        g_device = kMouse;
        if (e.button.button == SDL_BUTTON_LEFT) g_next.click = g_next.held = true;
        else if (e.button.button == SDL_BUTTON_RIGHT) g_next.hit[kBack] = true;
        else if (e.button.button == SDL_BUTTON_X1) g_next.hit[kPrev] = true;
        else if (e.button.button == SDL_BUTTON_X2) g_next.hit[kNext] = true;
        return true;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button == SDL_BUTTON_LEFT) g_next.held = false;
        return true;
    case SDL_EVENT_MOUSE_WHEEL:
        g_next.wheel += e.wheel.y;
        return true;
    default: return false;
    }
}

void PadInput(uint32_t b, int lx, int ly) {
    if (g_pad_prev == ~0u) { g_pad_prev = g_pad_mute = b; return; }
    if (BindPad(b) || PadSetupUp()) { g_pad_prev = g_pad_mute = b; return; }   // (the setup page listens to the pad itself)
    g_pad_mute &= b;
    b &= ~g_pad_mute;
    auto bit = [](int sdl) { return 1u << sdl; };
    static int stick = -1;     // the direction the stick holds (hysteresis, as menu.cpp StickToDpad)
    const float x = float(lx) / 32767, y = float(ly) / 32767, big = std::max(std::fabs(x), std::fabs(y));
    if (big < 0.35f) stick = -1;
    else if (big > 0.55f) stick = std::fabs(x) > std::fabs(y) ? (x < 0 ? kLeft : kRight) : (y < 0 ? kUp : kDown);
    uint32_t used = 0;
    for (const Btn k : {kOk, kBack, kAlt, kAlt2, kPrev, kNext, kPrevSub, kNextSub, kMenu}) SetDown(1, k, (b & MenuPadBits(k)) != 0, kPad), used |= MenuPadBits(k);
    const uint32_t l3 = bit(SDL_GAMEPAD_BUTTON_LEFT_STICK);   // the hints read aloud, while the stick's button has nothing else to do here
    if ((b & l3) && !(g_pad_prev & l3) && !(used & l3)) g_device = kPad, AloudHints();
    SetDown(1, kUp, (b & bit(SDL_GAMEPAD_BUTTON_DPAD_UP)) || stick == kUp, kPad);
    SetDown(1, kDown, (b & bit(SDL_GAMEPAD_BUTTON_DPAD_DOWN)) || stick == kDown, kPad);
    SetDown(1, kLeft, (b & bit(SDL_GAMEPAD_BUTTON_DPAD_LEFT)) || stick == kLeft, kPad);
    SetDown(1, kRight, (b & bit(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) || stick == kRight, kPad);
    g_pad_prev = b;
}
#else
bool Event(const SDL_Event&) { return false; }
void PadInput(uint32_t, int, int) {}
#endif

void PreviewPress(const char* s) {
    static const struct { const char* n; Btn b; } kN[] = {
        {"ok", kOk}, {"back", kBack}, {"alt", kAlt}, {"alt2", kAlt2}, {"prev", kPrev}, {"next", kNext}, {"prevsub", kPrevSub},
        {"nextsub", kNextSub}, {"up", kUp}, {"down", kDown}, {"left", kLeft}, {"right", kRight}, {"menu", kMenu},
    };
    for (auto& k : kN)
        if (!std::strcmp(k.n, s)) Press(k.b, g_device == kPad ? kPad : kKeyboard);
    float x, y;
    if (!std::strcmp(s, "pad")) g_device = kPad;
    if (std::sscanf(s, "mouse=%f/%f", &x, &y) == 2) g_mouse = {x * g_scale, y * g_scale}, g_device = kMouse;
    if (!std::strcmp(s, "click")) g_next.click = true, g_device = kMouse;
    if (!std::strcmp(s, "hold")) g_next.click = g_next.held = true, g_device = kMouse;      // "release" ends it: a drag
    if (!std::strcmp(s, "release")) g_next.held = false;
    if (std::sscanf(s, "wheel=%f", &x) == 1) g_next.wheel += x;
    if (!std::strncmp(s, "drop=", 5)) SaveDrop(s + 5);
    if (!std::strncmp(s, "text=", 5)) g_next.text += s + 5;
    if (!std::strcmp(s, "system")) SystemAsk(!g_sys.wanted);
    if (!std::strcmp(s, "goal")) GoalShow();
    if (!std::strcmp(s, "heal")) QuickHeal();
    if (!std::strcmp(s, "map")) xsgui::MapOpen(!xsgui::MapUp());   // the large map (ui/minimap.cpp)
    if (!std::strcmp(s, "hints")) AloudHints();                     // H: the hint bar read aloud
    xsgui::PhotoPreview(s);
    xsgui::InspectPreview(s);
#ifdef XSG_GPU_SDL
    if (!std::strncmp(s, "key=", 4)) {   // names joined by commas: held together
        std::vector<int> keys;
        for (const char* k = s + 4; *k;) {
            const char* end = std::strchr(k, ',');
            keys.push_back(int(SDL_GetScancodeFromName(std::string(k, end ? size_t(end - k) : std::strlen(k)).c_str())));
            k = end ? end + 1 : k + std::strlen(k);
        }
        for (const int k : keys) BindKey(k, true);
        for (const int k : keys) BindKey(k, false);
    }
    if (!std::strncmp(s, "input=", 6)) xsginput::TestInput(s + 6);   // synthetic SDL events, as [debug] input_test
#endif
    if (std::sscanf(s, "page=%f", &x) == 1) g_app.page = std::clamp(int(x), 0, kPages - 1), g_app.entered = true;
}

bool NoticeUp(double now) {
    std::string msg;
    bool bad;
    if (LinkNotice(&msg, &bad)) Say(msg.c_str(), bad, now);
    const bool ach = AchNoticeUp(now), goal = GoalUp(now), hint = HintUp(now);
    return ToastUp(now) || g_away || ach || goal || hint;
}
bool MouseInUse() { return g_device == kMouse; }
void KeyboardUsed() { if (g_device == kPad) g_device = kKeyboard; }
void PadUsed() { g_device = kPad; }
void FieldInput(bool mouse) { g_device = mouse ? kMouse : kKeyboard; }
void Away(bool away) { g_away = away; }
bool TextWanted() { return Active() && TextOpen(); }
void Say(const char* msg, bool bad, double now) {
    ui.t = now;                // the clock Draw will use
    Toast(msg, bad, false);
}
void SystemAsk(bool open) {
    if (open && g_app.on && S().core.screen == PM_SCREEN_CAMP) {   // it is a page there
        if (!g_app.closing) GoPage(kPgSystem);
        return;
    }
    g_sys.wanted = open;
}
bool SystemWanted() { return g_sys.wanted; }
void QuickKey(bool load) {
    if (Active()) return;
    Cmd k{load ? PM_SAVE_LOAD : PM_SAVE_QUICK};
    k.quiet = true;
    Send(k);
}

void QuickHeal() {
    if (Active()) return;
    Cmd k{PM_ITEMS_HEAL};
    k.arg[1] = xsgcfg::Get("game.quick_heal") == "items";
    k.quiet = true;
    Send(k);
}

/* What was pressed since the last frame. */
static Nav TakeNav(float h, double now) {
    Repeats(now);
    Nav nav = g_next;
    const bool held = g_next.held;
    g_next = Nav();
    g_next.held = held;
    g_scale = h / 1080.0f;
    nav.mouse = {g_mouse.x / g_scale, g_mouse.y / g_scale};
    return nav;
}

void ViewOpen() { InputReset(); }
void ViewBegin(ImDrawList* dl, float w, float h, float fb, double now) {
    const Nav nav = TakeNav(h, now);
    Begin(dl, w, h, fb, now, nav, g_device);
}

void DrawSetup(ImDrawList* dl, float w, float h, float fb, double now) {
    const Nav nav = TakeNav(h, now);
    Begin(dl, w, h, fb, now, nav, g_device);
    CrashUp() ? PageCrash() : PageSetup();   // the two screens that fill the window
    HintsDraw({ui.page.x, 1008, ui.page.w, 44});
    End();
}

void Draw(ImDrawList* dl, float w, float h, float fb, double now) {
    const PmShared& st = S();
    if (g_sys.on != (st.core.screen == PM_SCREEN_SYSTEM)) SysTurn(!g_sys.on, now);
    if (st.core.screen == PM_SCREEN_NONE) {   // only a notice, over the game
        Begin(dl, w, h, fb, now, Nav(), g_device);
        if (g_away) AwayDraw();
        GoalDraw();
        HintDraw();
        ToastDraw();
        AchNoticeDraw();
        End();
        return;
    }
    ArtPump();
    if (!g_sys.on && (!g_app.on || g_app.opened != st.core.opened)) AppOpen(st.core.opened, now);
    const Nav nav = TakeNav(h, now);
    Begin(dl, w, h, fb, now, nav, g_device);

    const float in = Smooth(float(now - (g_sys.on ? g_sys.t : g_app.t)) / 0.16f);
    ui.a = in;
    // over the blurred picture (the renderer draws that): ink, heavier at the top and the foot where text sits on it
    Fill({0, 0, ui.W, ui.H}, IM_COL32(6, 10, 18, 138));
    GradV({0, 0, ui.W, 300}, IM_COL32(4, 7, 13, 150), IM_COL32(4, 7, 13, 0));
    GradV({0, 780, ui.W, 300}, IM_COL32(4, 7, 13, 0), IM_COL32(4, 7, 13, 170));
    Ambient();

    const bool asked = g_q.kind != Question::kNone || g_app.closing;
    ui.block = asked || BookLooking();
    g_app.back = Hit(kBack);
    if (!g_member) {
        int ids[PM_CHARS];
        if (Members(ids)) g_member = ids[0];
    }
    const int screen = st.core.screen;
    if (screen == PM_SCREEN_CAMP) {
        if (Hit(kPrev)) Step(-1);
        if (Hit(kNext)) Step(1);
        if (PageLocked(g_app.page)) g_app.page = kPgParty;
        Header();
        const bool entered = g_app.entered;
        if (entered) AloudPage(_(kPageDef[g_app.page].name));
        const float k = Smooth(float(now - g_app.page_t) / 0.13f), keep = ui.a;
        ui.a *= k;
        kPageDef[g_app.page].draw({ui.page.x + float(g_app.dir) * (1 - k) * 26, 122, ui.page.w, 870});
        ui.a = keep;
        if (entered) g_app.entered = false;
    } else if (g_sys.on) {
        if (g_app.entered) AloudPage(SysTitle());
        SysHeader();
        if (g_q.kind == Question::kNone && xsgcfg::WriteFailed())   // (once, until a write works again: cfg.cpp)
            AskChoice(_("Settings not saved"), {_("OK")}, [](int) {}, 0, 0,
                      TS("Your settings could not be saved to %s. The disk may be full, or the folder may not allow writing. Your changes "
                         "still count until you quit the game.", xsgcfg::Path().c_str()));
        PageSystem({ui.page.x, 122, ui.page.w, 870});
        g_app.entered = false;
    } else {
        void (*draw)(const R&) = screen == PM_SCREEN_SHOP ? PageShop : screen == PM_SCREEN_MAIL ? PageUmn : screen == PM_SCREEN_THEATER ? PageTheater : screen == PM_SCREEN_NEWGAME ? PageNewGame : PageSave;
        draw({ui.page.x, 60, ui.page.w, 932});
        g_app.entered = false;
    }
    BookLookDraw(asked);
    if (g_app.back) {          // nobody had a use for it: out
        g_app.back = false;
        Sfx(PM_SFX_BACK);
        CloseMenu();
    }
    Hint(kBack, _("Close"));
    Footer(screen == PM_SCREEN_LOAD || screen == PM_SCREEN_THEATER || screen == PM_SCREEN_NEWGAME || g_sys.on);
    ToastDraw();
    AchNoticeDraw();
    QuestionDraw();
    End();
}

}  // namespace pcui
