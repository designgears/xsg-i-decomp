/* The native PC UI: the Progress page's Enemies view, the enemy book.  The enemies fought so far, by where they were first
 * fought; the chosen one in full.  What the player has not learned yet is a question mark: the name, what it is and where
 * once fought; what a win gives once beaten; the rest once analysed.  The data is the game's (pm_book.c); the turning model
 * is a sheet of pictures the new renderer took in a fight (eg_book.cpp), a silhouette until the enemy is beaten in this game: the
 * sheets are the PC's, shared by every save, the book is the save's.  OK or a click on it opens it large. */
#include "app.h"

#include "../engine/eg_book.h"
#include "../menu/cfg.h"
#ifdef XSG_GPU_SDL
#include "../xsg_input.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace pcui {
namespace {

List g_list;

const PmBook& B() { return S().book; }
bool All() { return xsgcfg::GetBool("game.progress_show_all"); }
ImU32 KindInk(int kind) { return kind == PM_BOOK_GNOSIS ? c::kGnosis : kind == PM_BOOK_MECH ? c::kMech : c::kBio; }

const char* Where(const PmBookEntry& e) {
    if (!e.met) return _("Not fought yet");
    return e.where >= 0 && e.where < PM_PROGRESS_AREAS ? S().progress.area[e.where].name : _("Elsewhere");
}

/* The ones to list: by where they were first fought, then in the game's order; those not met only when everything is shown */
std::vector<const PmBookEntry*> Shown() {
    std::vector<const PmBookEntry*> v;
    for (const PmBookEntry& e : B().e)
        if (e.named && (e.met || All())) v.push_back(&e);
    std::stable_sort(v.begin(), v.end(), [](const PmBookEntry* a, const PmBookEntry* b) {
        const int wa = a->met ? a->where : PM_BOOK_ELSEWHERE + 1, wb = b->met ? b->where : PM_BOOK_ELSEWHERE + 1;
        return wa < wb;
    });
    return v;
}

/* Two shown of one name (the game has three "U-TIC Soldier"): what tells this one from the others, of what the page shows of it anyway, the
   first that differs: what it is, where it was first fought, its level and HP once analysed, what a win gives once beaten; else A, B, C in
   the game's order.  "": no namesake. */
std::string Tell(const PmBookEntry& e, const std::vector<const PmBookEntry*>& shown) {
    std::vector<const PmBookEntry*> same;
    for (const PmBookEntry* o : shown)
        if (o != &e && !std::strcmp(o->name, e.name)) same.push_back(o);
    if (same.empty()) return "";
    const auto alone = [&](auto of) { return std::none_of(same.begin(), same.end(), [&](const PmBookEntry* o) { return of(*o) == of(e); }); };
    static const char* const kKind[] = {N_("Bio"), N_("Mech"), N_("Gnosis")};       // PM_BOOK_BIO..
    if (alone([](const PmBookEntry& x) { return x.kind; })) return _(kKind[std::clamp(e.kind, 0, 2)]);
    if (e.met && alone([](const PmBookEntry& x) { return std::string(Where(x)); })) return Where(e);
    const bool seen = e.analysed || All();
    if (seen && alone([](const PmBookEntry& x) { return x.level; })) return TS("Level %d", e.level);
    // TR: HP is hit points
    if (seen && alone([](const PmBookEntry& x) { return x.hp; })) return TS("%s HP", Group(e.hp).c_str());
    // TR: EXP is experience points
    if ((seen || e.beaten) && alone([](const PmBookEntry& x) { return x.exp; })) return TS("%s EXP", Group(e.exp).c_str());
    int before = 0;
    for (const PmBookEntry* o : same) before += o->id < e.id;
    return std::string(1, char('A' + before));
}

/* The name and, after it, what tells it from a namesake; returns where that ends */
float Name(Type t, float x, float mid, ImU32 ink, ImU32 ink2, const PmBookEntry& e, const std::string& tell, float maxw) {
    const float tw = tell.empty() ? 0 : std::min(TextW(kLabel, tell.c_str()), maxw * 0.45f);
    const float w = Text(t, x, mid, ink, e.name, kL, maxw - (tw ? tw + 12 : 0));
    if (!tw) return x + w;
    return x + w + 12 + Text(kLabel, x + w + 12, mid + 1, ink2, tell.c_str(), kL, tw);
}

void Row(const PmBookEntry& e, const std::string& tell, const R& r, Look l) {
    const R q = r.in(0, 2);
    Slab(q, l);
    PromptPs2(PM_GLYPH_BIO1 + e.kind, q.x + 16, q.cy(), 30, c::kText);
    const float w = e.beaten ? Text(kNum, q.r() - 18, q.y + 22, l == kFocus ? c::kInk : c::kText, Group(e.beaten).c_str(), kRt) : 0;
    if (e.analysed) Icon(kIcoS, ic::kEye, q.r() - 30, q.y + q.h - 17, l == kFocus ? c::kInk : c::kText3);
    Name(kRow, q.x + 60, q.y + 22, InkOf(l, e.met), Ink2Of(l, e.met), e, tell, q.w - 60 - w - 40);
    Text(kMicro, q.x + 60, q.y + q.h - 16, Ink2Of(l, e.met), Where(e), kL, q.w - 60 - 60);
}

/* A figure on a tile: its name small over it; "?" until it is known */
void Tile(const R& r, const char* name, const std::string& v, bool known, ImU32 ink = c::kText) {
    Fill(r, c::kRaised, 8);
    Text(kMicro, r.x + 14, r.y + 17, c::kText3, _(name), kL, r.w - 20);
    Text(kNum, r.r() - 14, r.b() - 21, known ? ink : c::kText3, known ? v.c_str() : "?", kRt, r.w - 20);
}

void Tiles(R& d, const char* const* names, const std::string* v, int n, bool known, float h = 64) {
    const float gap = 10, w = (d.w - gap * float(n - 1)) / float(n);
    const R row = d.top(h, 14);
    for (int i = 0; i < n; ++i) Tile({row.x + float(i) * (w + gap), row.y, w, row.h}, names[i], v[i], known);
}

/* The elements in a bit set, as chips; returns the next line's y */
float Elements(float x, float y, float right, int bits, ImU32 ground, ImU32 ink, const char* none) {
    float at = x;
    for (int i = 0; i < 8; ++i) {
        if (!(bits >> i & 1)) continue;
        const float w = TextW(kMicro, _(kElements[i])) + 18;
        if (at + w > right) at = x, y += 31;
        at += Chip(at, y, _(kElements[i]), ground, ink) + 6;
    }
    if (!bits) Text(kLabel, x, y + 13, c::kText3, _(none));
    return y + 31;
}

/* The model: it turns by itself, a drag, the arrows or the right stick turn it by hand.  Sides of the sheet between two are faded. */
float g_turn = 0;               // in sides, 0..kSides
float g_spin = 0;               // turns asked for by the arrows, still to go
double g_touched = -10;         // when the player last turned it: it waits a moment before it turns by itself again
struct Drag { bool on = false; ImVec2 from, last; float moved = 0; };

/* What the stage and the large view share: a drag across `r` turns it (true: it was a click, no drag); the stick; by itself */
bool Turn(Drag& d, const R& r, float span) {
    using eg::book::kSides;
    bool click = false;
    if (!ui.block && ui.nav.click && Over(r)) d = {true, ui.nav.mouse, ui.nav.mouse, 0};
    if (d.on && ui.nav.held) {
        const float dx = ui.nav.mouse.x - d.last.x;
        d.moved += std::fabs(dx) + std::fabs(ui.nav.mouse.y - d.last.y);
        g_turn -= dx / span * float(kSides) * 0.8f;         // the front goes with the mouse
        d.last = ui.nav.mouse;
        if (d.moved > 6) g_touched = ui.t, g_spin = 0;
    } else if (d.on) {
        click = d.moved <= 6 && Over(r);
        d.on = false;
    }
#ifdef XSG_GPU_SDL
    int ax[6];
    xsginput::PadAxes(ax);
    if (!ui.block && std::abs(ax[2]) > 8000) g_turn += float(ax[2]) / 32767.0f * ui.dt * float(kSides) * 0.5f, g_touched = ui.t, g_spin = 0;
#endif
    if (g_spin != 0) {          // an arrow turns it on by one side, eased
        const float step = std::copysign(std::min(std::fabs(g_spin), ui.motion ? std::max(0.05f, std::fabs(g_spin) * ui.dt * 14) : 9.0f), g_spin);
        g_turn += step, g_spin -= step, g_touched = ui.t;
    }
    if (ui.motion && ui.t - g_touched > 2.5) g_turn += ui.dt * float(kSides) / 14.0f;
    g_turn = std::fmod(g_turn, float(kSides));
    if (g_turn < 0) g_turn += float(kSides);
    return click;
}

/* The sheet's side at g_turn, and the next faded in over it, fitted into r times `zoom`, moved by `pan` (r's halves); a silhouette when
   not `won` */
void Model(const Picture& p, const R& r, bool won, float a, float zoom = 1, ImVec2 pan = {0, 0}) {
    using eg::book::kRow;
    using eg::book::kRows;
    using eg::book::kSides;
    const float cw = p.w / float(kRow), ch = p.h / float(kRows), k = std::min(r.w / cw, r.h / ch) * zoom;
    const R q{r.cx() - cw * k * 0.5f + pan.x * r.w * 0.5f, r.cy() - ch * k * 0.5f + pan.y * r.h * 0.5f, cw * k, ch * k};
    const int k0 = int(g_turn) % kSides, k1 = (k0 + 1) % kSides;
    const float f = g_turn - std::floor(g_turn);
    const ImU32 tint = won ? IM_COL32_WHITE : IM_COL32(0, 0, 0, 255);      // a silhouette, against its light
    const auto cell = [&](int i, float b) {
        const ImVec2 at{float(i % kRow) / float(kRow), float(i / kRow) / float(kRows)};
        Image(p.tex, q, at, {at.x + 1.0f / float(kRow), at.y + 1.0f / float(kRows)}, Fade(tint, a * b));
    };
    cell(k0, 1);
    cell(k1, f);
}

/* The large view: the whole screen, turned by a drag, the arrows or the right stick, zoomed by the wheel, Z and C or the triggers, moved
   by the left stick or a drag up and down once zoomed.  Back, or a click on its X, closes it.  The page says each frame what it shows;
   pcui.cpp draws it over the page, with the input. */
struct View {
    int id = -1;                // the enemy shown, -1: closed
    double t = 0, out = -1;     // when it opened, when it began to close
    float zoom = 1, zoom_to = 1;
    ImVec2 pan{0, 0};
    Drag drag;
    const PmBookEntry* e = nullptr;     // as the page last drew it
    std::string tell;
    double drawn = -1;
};
View g_view;
Drag g_stage;

void ViewOpen(int id) {
    g_view = View();
    g_view.id = id, g_view.t = ui.t;
    Sfx(PM_SFX_OK);
    Eat();              // the view is drawn later in this frame: the press that opened it must not close it
}

void ViewDraw(const PmBookEntry& e, const std::string& tell, bool won) {
    View& v = g_view;
    if (v.out < 0 && (Hit(kBack) || Hit(kOk))) v.out = ui.t, Sfx(PM_SFX_BACK);
    const float in = v.out >= 0 ? 1 - Smooth(float(ui.t - v.out) / 0.14f) : Smooth(float(ui.t - v.t) / 0.18f);
    if (v.out >= 0 && in <= 0) { v.id = -1; return; }
    const float keep = ui.a;
    ui.a *= in;
    Fill({0, 0, ui.W, ui.H}, IM_COL32(4, 7, 13, 250));
    const R stage{ui.side, 128, ui.W - 2 * ui.side, 846};
    Glow(stage.cx(), stage.cy(), stage.w * 0.34f, stage.h * 0.48f, Fade(KindInk(e.kind), won ? 0.10f : 0.24f));
    Glow(stage.cx(), stage.b() - 40, stage.w * 0.26f, 44, Fade(KindInk(e.kind), 0.18f));       // the floor it stands on

    // the head: what it is, its name, where it was first fought
    const R h{ui.page.x, 34, ui.page.w, 64};
    const float kw = PromptPs2(PM_GLYPH_BIO + e.kind, h.x, h.y + 20, 26, c::kText);
    Name(kHead, h.x + kw + 18, h.y + 20, c::kText, c::kText2, e, tell, h.w * 0.6f);
    Icon(kIcoS, ic::kMapPin, h.x + 10, h.y + 54, c::kText3);
    Text(kLabel, h.x + 28, h.y + 54, c::kText2, Where(e), kL, h.w * 0.6f);
    const R x{h.r() - 56, h.y + 4, 56, 56};
    const bool over_x = Over(x);
    Fill(x, over_x ? c::kRaised : c::kWell, 9);
    Icon(kIcoS, ic::kX, x.cx(), x.cy(), over_x ? c::kText : c::kText2);
    if (v.out < 0 && Clicked(x)) v.out = ui.t, Sfx(PM_SFX_BACK), Eat();

    // zoom: the wheel toward the pointer, Z and C, the triggers
    float wheel = Over(stage) ? ui.nav.wheel : 0;
    if (Hit(kPrevSub) || Hit(kDown)) wheel -= 1;
    if (Hit(kNextSub) || Hit(kUp)) wheel += 1;
    float glide = 0;
#ifdef XSG_GPU_SDL
    int ax[6];
    xsginput::PadAxes(ax);
    glide = (float(ax[5]) - float(ax[4])) / 32767.0f;
    if (std::fabs(glide) < 0.15f) glide = 0;
    if (std::abs(ax[0]) > 8000 || std::abs(ax[1]) > 8000) v.pan.x -= float(ax[0]) / 32767.0f * ui.dt * 1.4f, v.pan.y -= float(ax[1]) / 32767.0f * ui.dt * 1.4f;
#endif
    const float was = v.zoom_to;
    v.zoom_to = std::clamp(v.zoom_to * std::pow(1.25f, wheel) * std::pow(2.0f, glide * ui.dt * 2), 1.0f, 4.0f);
    if (wheel != 0 && Over(stage) && ui.device == kMouse) {     // what is under the pointer stays there
        const ImVec2 m{(ui.nav.mouse.x - stage.cx()) / (stage.w * 0.5f), (ui.nav.mouse.y - stage.cy()) / (stage.h * 0.5f)};
        v.pan.x = m.x - (m.x - v.pan.x) * v.zoom_to / was, v.pan.y = m.y - (m.y - v.pan.y) * v.zoom_to / was;
    }
    if (Hit(kLeft)) g_spin -= 1;
    if (Hit(kRight)) g_spin += 1;
    const float ylast = v.drag.last.y;
    if (v.out < 0) Turn(v.drag, stage, stage.w * 0.5f);
    if (v.drag.on && v.zoom_to > 1) v.pan.y += (v.drag.last.y - ylast) / (stage.h * 0.5f);
    v.zoom += (v.zoom_to - v.zoom) * Follow(14);
    const float room = v.zoom - 1;      // a picture zoomed in may move as far as its edge
    v.pan.x = std::clamp(v.pan.x, -room, room), v.pan.y = std::clamp(v.pan.y, -room, room);
    if (v.zoom_to <= 1) v.pan.x *= 1 - Follow(13), v.pan.y *= 1 - Follow(13);   // back to the middle, as 0.8 a frame did at 60

    bool missing = false;
    const Picture p = BookModel(e.id, &missing);
    PushClip(stage);
    if (p.tex) {
        const float grow = 0.94f + 0.06f * in;
        Model(p, stage.in(stage.w * (1 - grow) * 0.5f, stage.h * (1 - grow) * 0.5f), won, 1, v.zoom, v.pan);
        if (!won) TextAt(kHead, 2, stage.cx(), stage.cy(), Fade(c::kText3, 0.8f), "?", kC);
    }
    PopClip();

    // what turns and zooms it, for the device in use
    const char* how = ui.device == kPad ? _("Right stick turns it, the triggers zoom, the left stick moves it")
                                        : _("Drag or arrows to turn it, the wheel or Up and Down to zoom");
    Text(kLabel, ui.W * 0.5f, 986, c::kText3, how, kC);
    Hint(kBack, _("Back"));
    Hint(kPrevSub, _("Zoom out"));
    Hint(kNextSub, _("Zoom in"));
    Eat();              // nothing under it gets this frame's presses
    ui.a = keep;
}

void Stage(const R& r, const PmBookEntry& e, bool won) {
    Fill(r, c::kWell, 10);
    PushClip(r);
    Glow(r.cx(), r.cy() - r.h * 0.04f, r.w * 0.46f, r.h * 0.42f, Fade(KindInk(e.kind), won ? 0.10f : 0.24f));
    Glow(r.cx(), r.b() - r.h * 0.10f, r.w * 0.40f, r.h * 0.07f, Fade(KindInk(e.kind), 0.16f));      // the floor it stands on
    bool missing = false;
    const Picture p = BookModel(e.id, &missing);
    const bool click = g_view.id < 0 && Turn(g_stage, r, r.w);
    const float in = Ease(Key("book model", e.id), p.tex ? 1.0f : 0.0f, 9);
    if (p.tex) {
        Model(p, r.in(4), won, in);
        if (!won) Text(kHead, r.cx(), r.cy(), Fade(c::kText3, 0.8f * in), "?", kC);
        // the large view: a click on the stage, or this
        const R b{r.r() - 48, r.b() - 48, 40, 40};
        const float lit = Ease(Key("book look"), Over(r) ? 1.0f : 0.0f, 14);
        Fill(b, Fade(Over(b) ? c::kRaised : c::kPanel, 0.6f + 0.4f * lit), 7);
        Icon(kIcoS, ic::kMagnifyingGlass, b.cx(), b.cy(), Over(b) ? c::kText : Fade(c::kText2, 0.6f + 0.4f * lit));
        if (click) ViewOpen(e.id);
    } else if (missing) {
        Icon(kIcoL, e.kind == PM_BOOK_MECH ? ic::kRobot : ic::kSkull, r.cx(), r.cy() - 22, Fade(KindInk(e.kind), 0.7f));
        Text(kMicro, r.cx(), r.cy() + 34, c::kText2, _("No picture yet"), kC, r.w - 16);
        Text(kMicro, r.cx(), r.cy() + 56, c::kText3, _("Taken in a fight with it"), kC, r.w - 16);
    }
    const float hint = Ease(Key("book hint"), p.tex && (Over(r) || ui.device == kPad) && !g_stage.on ? 1.0f : 0.0f, 10);
    if (hint > 0.01f) Text(kMicro, r.cx() - 24, r.b() - 28, Fade(c::kText3, hint), ui.device == kPad ? _("Right stick turns it") : _("Drag to turn it"), kC, r.w - 64);
    PopClip();
}

std::string Pct(int p) { return std::to_string(p) + " %"; }

void Drop(R& d, const char* tag, const char* name, int look, int pct, bool known, bool stolen) {
    const R q = d.top(44);
    Text(kLabel, q.x, q.cy(), c::kText2, _(tag));
    if (!known && stolen && name[0]) {         // what was stolen is known by its name: Steal said it
        Icon(kIcoS, LookIcon(look, 0), q.x + 134, q.cy(), c::kGold);
        const float w = Chip(q.r() - TextW(kMicro, _("Stolen")) - 18, q.cy() - 13, _("Stolen"), Fade(c::kGold, 0.25f), c::kText);
        Text(kRow, q.x + 160, q.cy(), c::kText, name, kL, q.w - 160 - w - 20);
    } else if (!known) {
        Text(kRow, q.x + 120, q.cy(), c::kText3, "?");
    } else if (!name[0]) {
        Text(kRow, q.x + 120, q.cy(), c::kText3, _("Nothing"));
    } else {
        Icon(kIcoS, LookIcon(look, 0), q.x + 134, q.cy(), c::kGold);
        float w = Text(kNum, q.r(), q.cy(), c::kText, Pct(pct).c_str(), kRt);
        if (stolen) w += Chip(q.r() - w - 14 - TextW(kMicro, _("Stolen")) - 18, q.cy() - 13, _("Stolen"), Fade(c::kGold, 0.25f), c::kText) + 14;
        Text(kRow, q.x + 160, q.cy(), c::kText, name, kL, q.w - 160 - w - 20);
    }
    Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
}

void Detail(R d, const PmBookEntry& e, const std::string& tell) {
    const bool won = e.beaten > 0 || e.analysed || All(), seen = e.analysed || All();
    // the model beside the head and the figures
    const float sw = std::floor(std::min(300.0f, d.w * 0.3f)), top = 64 + 18 + 32 + 2 * (64 + 14);
    Stage({d.r() - sw, d.y, sw, top - 14}, e, e.beaten > 0 || All());
    R l{d.x, d.y, d.w - sw - 24, top};
    d.top(top);
    // the head: what it is, its name, where and how often
    const R h = l.top(64, 18);
    Fill({h.x, h.y, 64, 64}, c::kWell, 10);
    Glow(h.x + 32, h.y + 32, 40, 40, Fade(KindInk(e.kind), 0.22f));
    Icon(kIcoM, e.kind == PM_BOOK_MECH ? ic::kRobot : ic::kSkull, h.x + 32, h.y + 32, KindInk(e.kind));
    float bw = 0;
    if (e.beaten) {
        bw = Text(kHead, h.r(), h.y + 20, c::kText, Group(e.beaten).c_str(), kRt);
        // TR: under the count of defeats, drawn above it: "time defeated" after 1, "times defeated" after more
        bw = std::max(bw, Text(kMicro, h.r(), h.y + 50, c::kText3, TNS(e.beaten, "time defeated", "times defeated").c_str(), kRt));
    }
    Name(kHead, h.x + 84, h.y + 20, c::kText, c::kText2, e, tell, h.w - 84 - bw - 24);
    const float kw = PromptPs2(PM_GLYPH_BIO + e.kind, h.x + 84, h.y + 50, 26, c::kText);
    Icon(kIcoS, ic::kMapPin, h.x + 84 + kw + 22, h.y + 50, c::kText3);
    Text(kLabel, h.x + 84 + kw + 40, h.y + 50, c::kText2, Where(e), kL, h.w - 84 - kw - 40 - bw - 24);

    const PmChars& ch = S().chars;
    Heading(l.x, l.y + 12, _("Figures"), l.w);
    l.top(32);
    {
        const char* n1[5] = {N_("Level"), ch.stat_short[PM_CHARS_HP], ch.stat_short[PM_CHARS_EP], ch.stat_short[PM_CHARS_STR], ch.stat_short[PM_CHARS_VIT]};
        const std::string v1[5] = {std::to_string(e.level), Group(e.hp), Group(e.ep), Group(e.str), Group(e.vit)};
        Tiles(l, n1, v1, 5, seen);
        const char* n2[5] = {ch.stat_short[PM_CHARS_EATK], ch.stat_short[PM_CHARS_EDEF], ch.stat_short[PM_CHARS_DEX], ch.stat_short[PM_CHARS_EVA], ch.stat_short[PM_CHARS_AGL]};
        const std::string v2[5] = {Group(e.eatk), Group(e.edef), Group(e.dex), Group(e.eva), Group(e.agl)};
        Tiles(l, n2, v2, 5, seen);
    }

    // weak to, and what it resists, side by side
    {
        const float half = (d.w - 32) * 0.5f;
        Heading(d.x, d.y + 12, _("Weak to"), half);
        Heading(d.x + half + 32, d.y + 12, _("Resists"), half);
        d.top(32);
        float y1 = d.y, y2 = d.y;
        if (!seen) {
            Text(kRow, d.x, d.y + 13, c::kText3, "?");
            Text(kRow, d.x + half + 32, d.y + 13, c::kText3, "?");
            y1 = y2 = d.y + 31;
        } else {
            y1 = Elements(d.x, d.y, d.x + half, e.weak, Fade(c::kUp, 0.3f), c::kText, N_("Nothing"));
            y2 = Elements(d.x + half + 32, d.y, d.r(), e.resist, Fade(c::kDown, 0.3f), c::kText, N_("Nothing"));
            if (e.resist) {
                char how[96];
                if (e.resist_how == PM_BOOK_ABSORBS && e.resist_pct == 100) TF(how, sizeof how, "Absorbs them");
                else if (e.resist_how == PM_BOOK_ABSORBS) TF(how, sizeof how, "Absorbs %d %% of them", e.resist_pct);
                else if (e.resist_pct) TF(how, sizeof how, "Takes %d %% of the damage", e.resist_pct);
                else TF(how, sizeof how, "Takes no damage");
                Text(kMicro, d.x + half + 32, y2 + 10, c::kText2, how, kL, half);
                y2 += 26;
            }
        }
        d.top(std::max(y1, y2) - d.y + 16);
    }

    Heading(d.x, d.y + 12, _("A win gives"), d.w);
    d.top(32);
    {
        const char* n[5] = {N_("Experience"), N_("Money"), N_("T.Pts"), N_("E.Pts"), N_("S.Pts")};
        const std::string v[5] = {Group(e.exp), Group(e.money) + " G", Group(e.tpts), Group(e.epts), Group(e.spts)};
        Tiles(d, n, v, 5, won);
    }

    Heading(d.x, d.y + 12, _("Drops"), d.w);
    d.top(26);
    Drop(d, N_("Often"), e.item, e.item_look, e.item_pct, seen, e.stolen_item);
    Drop(d, N_("Rarely"), e.rare, e.rare_look, e.rare_pct, seen, e.stolen_rare);
    if (seen && (e.item[0] || e.rare[0])) {
        const std::string steal = e.item[0] && e.rare[0] ? TS("Steal takes %s first, then %s.", e.rare, e.item)
                                                         : TS("Steal takes %s.", e.rare[0] ? e.rare : e.item);
        Icon(kIcoS, ic::kHandFist, d.x + 12, d.y + 24, c::kText3);
        Text(kLabel, d.x + 34, d.y + 24, c::kText2, steal.c_str(), kL, d.w - 34);
        d.top(44);
    }
    if (!seen && d.h > 40)
        // TR: Analyze is the battle command
        Text(kLabel, d.x, d.y + 30, c::kText3, e.beaten ? _("Use Analyze in battle to learn its figures, weaknesses and drops.")
                                                        : _("Defeat it to learn what a win gives. Analyze tells the rest."), kL, d.w);
}

}  // namespace

const char* const kElements[8] = {N_("Beam"), N_("Spirit"), N_("Lightning"), N_("Fire"), N_("Ice"), N_("Pierce"), N_("Slash"), N_("Hit")};

void ProgressBook(R b) {
    const PmBook& k = B();
    if (!k.ready) { Panel(b); return; }
    const std::vector<const PmBookEntry*> v = Shown();
    if (v.empty()) { Panel(b); Empty(b, ic::kSkull, _("No enemies yet. Each is added here when you first fight it.")); return; }
    R left = b.left(std::floor(b.w * 0.40f), 24);
    Panel(left);
    Panel(b);
    R in = left.in(12, 10);
    {
        const R t = in.top(44, 6);
        char s[96];
        TF(s, sizeof s, "%d of %d fought", k.met, k.named);
        Text(kLabel, t.x + 14, t.cy(), c::kText2, s);
        TFN(s, sizeof s, k.analysed, "%d analyzed", "%d analyzed", k.analysed);
        Icon(kIcoS, ic::kEye, t.r() - 14 - TextW(kLabel, s) - 18, t.cy(), c::kText3);
        Text(kLabel, t.r() - 14, t.cy(), c::kText2, s, kRt);
        Line(t.x, t.b(), t.r(), t.b(), c::kLine, 1);
    }
    const int n = int(v.size());
    std::vector<std::string> tells;
    for (const PmBookEntry* e : v) tells.push_back(Tell(*e, v));
    const int was = g_list.sel;
    g_list.sel = std::clamp(g_list.sel, 0, n - 1);
    const int act = ListRun(g_list, in, 62, n, true, [&](int i, const R& r, Look l) { Row(*v[size_t(i)], tells[size_t(i)], r, l); });
    if (g_list.sel != was) Again(Key("book detail"));
    const PmBookEntry& e = *v[size_t(g_list.sel)];
    bool missing = false;
    if (BookModel(e.id, &missing).tex) {        // (without a picture OK does nothing: the stage says why)
        Hint(kOk, _("Look closer"));
        if (act >= 0) ViewOpen(e.id);
    }
    const float a = In(Key("book detail"), 0.22f), keep = ui.a;
    ui.a *= a;
    Detail(b.in(36, 26), e, tells[size_t(g_list.sel)]);
    ui.a = keep;
    // the large view's enemy (pcui.cpp draws it over the page, which gets no input meanwhile)
    for (int i = 0; i < n; ++i)
        if (v[size_t(i)]->id == g_view.id) g_view.e = v[size_t(i)], g_view.tell = tells[size_t(i)], g_view.drawn = ui.t;
}

bool BookLooking() { return g_view.id >= 0; }

void BookLookDraw(bool asked) {
    View& v = g_view;
    if (v.id < 0) return;
    if (v.drawn != ui.t || !v.e) { v = View(); return; }       // the page was not drawn (another page, the menu shut): it is shut too
    const bool keep = ui.block;
    ui.block = asked;
    ViewDraw(*v.e, v.tell, v.e->beaten > 0 || All());
    ui.block = keep;
}

}  // namespace pcui
