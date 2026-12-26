/* The native PC UI: the Theater, from the title.  Chapters, the scenes of one, and the chosen scene with what can be done
 * with it.  What there is, what may be shown of it and what plays is the game's (port/runtime/pcmenu/pm_theater.c). */
#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace pcui {
namespace {

enum Column { kChapters, kScenes, kButtons };
int g_col = kScenes;
int g_button;
int g_looked = -1;              // the chapter whose scenes g_scenes is about
int g_tab;                      // 0 the scenes, 1 the music (page_music.cpp)
bool g_reveal;                  // scroll the lists to what is chosen
List g_chapters, g_scenes;

const PmTheater& Th() { return S().theater; }

/* ------------------------------------------------------------- words */
std::string Where(const char* area, const char* place) {   // "Lab, Woglinde", as the saves say it
    if (*place && *area) return std::string(place) + xsg_lang_sep() + area;
    return *place ? place : area;
}
/* What is said first names a scene best; the game has no titles for them */
std::string Name(const PmTheaterScene& s) {
    if (!s.open) return _("Not seen yet");
    if (s.line[0]) return s.line;
    const std::string at = Where(s.area, s.place);
    return s.film ? _("Movie") : at.empty() ? _("Cutscene") : at;
}
std::string Sub(const PmTheaterScene& s, int number) {
    const std::string at = Where(s.area, s.place);
    if (s.open && s.line[0] && !at.empty()) return TS("Scene %d. %s", number, at.c_str());
    return TS("Scene %d", number);
}

/* ------------------------------------------------------------- what can be done */
void Play(int scene, bool on) {
    if (!Th().scenes[scene].open) { Toast(_("You have not seen this scene yet."), true); return; }
    if (Waiting()) return;
    Cmd k{PM_THEATER_PLAY};
    k.arg[0] = scene, k.arg[1] = on;
    Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
}

void AskAll() {
    if (Th().all) {
        Send(PM_THEATER_ALL, 0);
        Sfx(PM_SFX_OK);
        Toast(_("Scenes you have not seen are hidden again."), false);
        return;
    }
    AskYes(_("Unlock every scene?"),
           _("You will see pictures and lines from parts of the story you have not reached, up to the ending. You can hide them again at any time."),
           _("Unlock"), [] { Send(PM_THEATER_ALL, 1); }, true);
}

/* ------------------------------------------------------------- drawing */
constexpr int kOrder[] = {3, 2, 1, 5, 6, 7};
void FaceLine(float x, float y, float size, uint32_t cast) {
    for (int id : kOrder) {
        if (!((cast >> id) & 1)) continue;
        const R f{x, y, size, size};
        Fill(f, c::kWell);
        Face(id, f);
        x += size + 6;
    }
}
/* Up to three of them side by side, filling r; returns how many */
int Faces(const R& r, uint32_t cast) {
    int who[3], n = 0;
    for (int id : kOrder)
        if ((cast >> id) & 1 && n < 3) who[n++] = id;
    for (int i = 0; i < n; ++i) Face(who[i], {r.x + r.w * float(i) / float(n), r.y, r.w / float(n), r.h}, 0, 0.45f);
    return n;
}

/* The scene's picture filling r, or what stands for it */
void Shot(const PmTheaterScene& s, const R& r, bool small, float cut = 0) {
    Fill(r, c::kWell, cut);
    const IconSize size = r.h > 200 ? kIcoL : kIcoM;
    if (!s.open) { Icon(size, ic::kLock, r.cx(), r.cy(), c::kText3); return; }
    Picture p;
    if (s.pic_w) p = SavePicture(Key("theater", s.ev, small), std::string(Th().dir) + "/" + std::to_string(s.ev) + ".rgb", 0, s.pic_w, s.pic_h, small);
    if (!p.tex) {              // not kept yet: who is in it
        const int n = Faces(r, s.cast);
        if (!n) Icon(size, s.film ? ic::kPlay : ic::kImage, r.cx(), r.cy(), c::kText3);
        return;
    }
    const float part = (r.w / r.h) / (p.w / p.h);
    const ImVec2 a{part < 1 ? (1 - part) / 2 : 0, part > 1 ? (1 - 1 / part) / 2 : 0};
    Image(p.tex, r, a, {1 - a.x, 1 - a.y}, IM_COL32_WHITE, cut);
}

void ChapterRow(int i, const R& r, Look l) {
    const PmTheaterChapter& c = Th().chapters[i];
    const bool open = c.area[0] != 0;
    const R q = r.in(0, 3);
    Slab(q, l);
    char n[24];
    std::snprintf(n, sizeof n, "%d", i + 1);
    Text(kNum, q.x + 30, q.cy(), Ink2Of(l, open), n, kC);
    std::snprintf(n, sizeof n, "%d / %d", c.seen, c.n);
    const float w = Text(kLabel, q.r() - 16, q.cy(), Ink2Of(l, open), n, kRt);
    if (!open) {
        Icon(kIcoS, ic::kLock, q.x + 70, q.cy(), Ink2Of(l, false));
        return;
    }
    Text(kRow, q.x + 58, q.y + 21, InkOf(l), c.area, kL, q.w - 90 - w);
    Text(kLabel, q.x + 58, q.y + 49, Ink2Of(l), c.place, kL, q.w - 90 - w);
}

void SceneRow(const PmTheaterScene& s, int number, const R& r, Look l) {
    const R q = r.in(0, 3);
    if (l == kPlain) Fill(q, Fade(c::kRaised, 0.35f), 12);
    Slab(q, l, 12);
    const float ph = q.h - 14;
    const R pic{q.x + 7, q.y + 7, std::floor(ph * 16 / 9), ph};
    Shot(s, pic, true);
    const float x = pic.r() + 18, w = q.r() - 20 - x;
    if (s.film && s.pic_w) Icon(kIcoS, ic::kPlay, pic.x + 18, pic.b() - 16, c::kText);
    Text(kRow, x, q.y + 28, InkOf(l, s.open != 0), Name(s).c_str(), kL, w);
    Text(kLabel, x, q.b() - 26, Ink2Of(l, s.open != 0), Sub(s, number).c_str(), kL, w);
}

/* The chosen scene; *hit: 0 play it, 1 from here on */
bool Detail(const PmTheaterScene& s, int number, const R& r, int* hit) {
    Panel(r);
    R in = r;
    Shot(s, in.top(std::floor(std::min(r.w * 9 / 16, r.h * 0.5f))), false);
    in = in.in(28, 26);
    static const struct { const char *label, *icon; } kDo[2] = {{N_("Play"), ic::kPlay}, {N_("Play from here on"), ic::kArrowRight}};
    R foot = in.bottom(112, 20);
    bool pressed = false;
    for (int i = 0; i < 2; ++i) {
        const R b = foot.top(52, 8);
        const bool focus = g_col == kButtons && g_button == i;
        const Look l = focus ? kFocus : Over(b) && s.open ? kHover : kPlain;
        if (l != kFocus) Fill(b, c::kRaised, 9);
        Slab(b, l);
        Icon(kIcoS, kDo[i].icon, b.x + 28, b.cy(), InkOf(l, s.open != 0));
        Text(kRow, b.x + 54, b.cy(), InkOf(l, s.open != 0), _(kDo[i].label), kL, b.w - 66);
        if ((focus && Hit(kOk)) || Clicked(b)) *hit = i, pressed = true;
    }
    const float h = Para(kHead, in.x, in.y, in.w, s.open ? c::kText : c::kText3, Name(s).c_str(), 3);
    in.top(h + 14);
    Text(kLabel, in.x, in.y + 10, c::kText2, Sub(s, number).c_str(), kL, in.w);
    in.top(42);
    if (s.cast && in.h > 56) FaceLine(in.x, in.y, 56, s.cast), in.top(74);
    const char* note = !s.open ? _("Watch it in the story first, or unlock every scene.") : !s.film && !s.pic_w ? _("A picture is kept once the scene has played.") : "";
    if (in.h > LineH(kLabel)) Para(kLabel, in.x, in.y, in.w, c::kText3, note, int(in.h / LineH(kLabel)));
    return pressed;
}

void Reveal(List& l, const R& area, float row_h) {
    const float y = float(l.sel) * row_h;
    l.target = l.scroll = std::max(0.0f, y - (area.h - row_h) * 0.5f);
}

}  // namespace

void PageTheater(const R& body) {
    const PmTheater& t = Th();
    if (!t.n) return;
    if (Entered()) {
        const int at = std::clamp(t.at, 0, t.n - 1);
        g_chapters = g_scenes = List();
        g_chapters.sel = g_looked = t.scenes[at].chapter;
        for (int i = 0; i < at; ++i) g_scenes.sel += t.scenes[i].chapter == g_looked;
        g_col = kScenes;
        g_button = 0;
        g_reveal = true;
        g_tab = 0;
        MusicLeave(false);
    }

    R b = body;
    const R head = b.top(76, 16);
    const float tw = Text(kTitle, head.x, head.cy(), c::kText, _("Theater"));
    static const char* const kTabs[] = {N_("Scenes"), N_("Music")};
    const int was = g_tab;
    if (Hit(kPrevSub) || Hit(kNextSub)) g_tab ^= 1;
    float x = head.x + tw + 30;
    x += Prompt(kPrevSub, x, head.cy() + 6, 24) + 8;
    Tabs({x, head.y + 14, head.r() - x, 52}, kTabs, 2, &g_tab, kRow, 17);
    for (const char* name : kTabs) x += TextW(kRow, _(name)) + 38;
    x += Prompt(kNextSub, x + 4, head.cy() + 6, 24) + 36;
    if (g_tab != was) {
        Sfx(PM_SFX_MOVE);
        if (was == 1) MusicLeave(true);
    }
    if (g_tab == 1) {
        PageMusic(b, {x, head.y, head.r() - x, head.h});
        return;
    }
    char say[96];
    TF(say, sizeof say, "%d of %d scenes seen. Nothing you watch here changes your game or your saves.", t.n_seen, t.n);
    Text(kRow, x, head.cy() + 8, c::kText2, say, kL, head.r() - x);

    // ---- the chapters
    const R left = b.left(std::floor(std::clamp(b.w * 0.23f, 320.0f, 400.0f)), 20);
    Panel(left);
    const R chapters = left.in(12, 10);
    const float ch = 82;
    if (Hit(kPrev) && g_chapters.sel > 0) --g_chapters.sel, g_reveal = true, Sfx(PM_SFX_MOVE);
    if (Hit(kNext) && g_chapters.sel + 1 < t.n_chapters) ++g_chapters.sel, g_reveal = true, Sfx(PM_SFX_MOVE);
    if (g_reveal) Reveal(g_chapters, chapters, ch);
    int hit = ListRun(g_chapters, chapters, ch, t.n_chapters, g_col == kChapters, [](int i, const R& r, Look l) { ChapterRow(i, r, l); });
    if (g_chapters.clicked) g_col = kChapters;
    const int chapter = std::clamp(g_chapters.sel, 0, std::max(0, t.n_chapters - 1));
    if (chapter != g_looked) {
        g_looked = chapter;
        g_scenes = List();
        g_button = 0;
        if (g_col == kButtons) g_col = kScenes;
        Send(PM_THEATER_LOOK, chapter);
    }
    if (hit >= 0 || (g_col == kChapters && Hit(kRight))) {
        g_col = kScenes;
        Sfx(PM_SFX_OK);
        Eat();
    }

    // ---- its scenes
    int first = 0, n = 0;
    while (first < t.n && t.scenes[first].chapter != chapter) ++first;
    while (first + n < t.n && t.scenes[first + n].chapter == chapter) ++n;
    if (!n) return;
    const R mid = b.left(std::floor(b.w * 0.54f), 20);
    Panel(mid);
    const R scenes = mid.in(12, 10);
    const float row_h = 100;
    if (g_reveal) Reveal(g_scenes, scenes, row_h);
    g_reveal = false;
    hit = ListRun(g_scenes, scenes, row_h, n, g_col == kScenes, [&](int i, const R& r, Look l) { SceneRow(t.scenes[first + i], i + 1, r, l); });
    if (g_scenes.clicked) g_col = kScenes;
    const int scene = first + std::clamp(g_scenes.sel, 0, n - 1);
    const PmTheaterScene& s = t.scenes[scene];
    if (hit >= 0) {
        Eat();
        Play(scene, false);
    } else if (g_col == kScenes && Hit(kLeft)) {
        g_col = kChapters;
        Sfx(PM_SFX_MOVE);
        Eat();
    } else if (g_col == kScenes && Hit(kRight) && s.open) {
        g_col = kButtons;
        g_button = 0;
        Sfx(PM_SFX_MOVE);
        Eat();
    }

    // ---- the chosen one
    if (g_col == kButtons) {
        if (!s.open) g_col = kScenes;
        if (Hit(kUp) || Hit(kDown)) g_button ^= 1, Sfx(PM_SFX_MOVE);
        if (Hit(kLeft) || Back()) g_col = kScenes, Eat();
    }
    int pressed = 0;
    if (Detail(s, scene - first + 1, b, &pressed)) {
        Eat();
        Play(scene, pressed == 1);
    }

    // ---- the foot
    if (Hit(kAlt)) { Eat(); AskAll(); }
    if (g_col == kChapters) Hint(kOk, _("Scenes"));
    else Hint(kOk, g_col == kButtons && g_button ? _("Play from here on") : _("Play"));
    // TR: More, the scene's buttons (Play, Play from here on)
    if (g_col == kScenes && s.open) Hint(kRight, _("More"));
    if (g_col == kScenes && Back()) g_col = kChapters;      // a level at a time
    Hint(kPrev, _("Previous chapter"));
    Hint(kNext, _("Next chapter"));
    Hint(kAlt, t.all ? _("Hide unseen scenes") : _("Unlock every scene"));
    if (g_col == kButtons) Hint(kBack, _("Back"));
}

}  // namespace pcui
