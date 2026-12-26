/* The native PC UI: the music player, the Theater's second tab.  The game's pieces, and the one that plays with what can
 * be done with it.  What there is, whether it may be played and the playing are the game's (port/runtime/pcmenu/
 * pm_music.c); the order, repeat and shuffle are this page's: when a piece has ended it asks for the next one. */
#include "app.h"
#include "../menu/cfg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace pcui {
namespace {

enum Column { kPieces, kControls };
/* The controls, in rows: the transport, the ways it goes on, the volume */
enum Control { kBack1, kPlayPause, kFwd1, kRepeat, kShuffle, kFade, kVolume, kControlCount };
constexpr int kRowOf[kControlCount] = {0, 0, 0, 1, 1, 1, 2};
int g_col = kPieces;
int g_ctl = kPlayPause;
List g_list;
bool g_reveal;
int g_asked = -1;               // the piece this page last asked for
uint32_t g_ended;               // the game's count of ended pieces, as last seen
std::vector<int> g_order;       // the open pieces in the order they play: the list's, or shuffled
uint32_t g_order_of;            // ... made for these open pieces (bits)
bool g_order_shuffled;
bool g_drag;                    // the mouse holds the volume
bool g_here;                    // the tab was drawn last frame: its state is current
constexpr int kHist = 72;
float g_hist[kHist];            // the level, newest last
float g_peak;                   // the loudest since the last step of the history
double g_step;

const PmMusic& Mu() { return S().music; }

bool Shuffle() { return xsgcfg::GetBool("audio.music_shuffle"); }
bool FadeOut() { return xsgcfg::GetBool("audio.music_fade"); }
std::string Repeat() { return xsgcfg::Get("audio.music_repeat"); }   // off, all, one
constexpr int kFadeRounds = 2;

std::string Time(int ms) {
    char s[16];
    const int t = std::max(0, ms) / 1000;
    std::snprintf(s, sizeof s, "%d:%02d", t / 60, t % 60);
    return s;
}
std::string Title(const PmMusicPiece& p) { return p.open ? p.title : _("Not heard yet"); }
std::string Sub(const PmMusicPiece& p, int number) {
    if (!p.open) return TS("Piece %d", number);
    return p.where;
}

/* ------------------------------------------------------------- the order */
void Order() {
    const PmMusic& m = Mu();
    uint32_t open = 0;
    for (int i = 0; i < m.n; ++i) open |= uint32_t(m.pieces[i].open != 0) << i;
    if (open == g_order_of && Shuffle() == g_order_shuffled) return;
    g_order_of = open;
    g_order_shuffled = Shuffle();
    g_order.clear();
    for (int i = 0; i < m.n; ++i)
        if (m.pieces[i].open) g_order.push_back(i);
    if (!g_order_shuffled || g_order.size() < 2) return;
    static std::mt19937 rng{std::random_device{}()};
    std::shuffle(g_order.begin(), g_order.end(), rng);
}
/* The piece `way` places from `from` in the order; -1: none (the end of it, without wrapping round) */
int Step(int from, int way, bool wrap) {
    const int n = int(g_order.size());
    if (!n) return -1;
    const auto at = std::find(g_order.begin(), g_order.end(), from);
    int k = at == g_order.end() ? (way > 0 ? -1 : n) : int(at - g_order.begin());
    k += way;
    if (k < 0 || k >= n) {
        if (!wrap) return -1;
        k = (k % n + n) % n;
    }
    return g_order[k];
}
int Current() { return Mu().current >= 0 ? Mu().current : g_asked; }

/* ------------------------------------------------------------- what can be done */
void Play(int i) {
    const PmMusic& m = Mu();
    if (i < 0 || i >= m.n) return;
    if (!m.pieces[i].open) { Toast(_("You have not heard this piece yet."), true); return; }
    Cmd k{PM_MUSIC_PLAY};
    k.arg[0] = i, k.arg[1] = FadeOut() ? kFadeRounds : 0;
    g_asked = i;
    g_list.sel = i;
    g_reveal = true;
    Send(k, [](const PmReply& r) { if (r.code != PM_OK) g_asked = -1; });
}
void PlayPause() {
    const PmMusic& m = Mu();
    if (m.current >= 0) {
        Send(PM_MUSIC_PAUSE, !m.paused);
        Sfx(PM_SFX_OK);
    } else {
        Play(g_list.sel);
    }
}
/* Back: the beginning of this one, or the one before it near its beginning */
void Previous() {
    const PmMusic& m = Mu();
    const int cur = Current() >= 0 ? Current() : g_list.sel;
    Order();
    Play(m.current >= 0 && m.elapsed_ms > 3000 ? cur : Step(cur, -1, true));
}
void Next() {
    const int cur = Current() >= 0 ? Current() : g_list.sel;
    Order();
    Play(Step(cur, 1, true));
}
void Toggle(const char* key) {
    xsgcfg::Set(key, xsgcfg::GetBool(key) ? "0" : "1");
    Sfx(PM_SFX_OK);
}
void TurnRepeat() {
    const std::string r = Repeat();
    xsgcfg::Set("audio.music_repeat", r == "all" ? "one" : r == "one" ? "off" : "all");
    Sfx(PM_SFX_OK);
}
void TurnFade() {
    Toggle("audio.music_fade");
    Send(PM_MUSIC_FADE, FadeOut() ? kFadeRounds : 0);
}
void Volume(int v) {
    v = std::clamp(v, 0, 100);
    if (v != xsgcfg::GetInt("audio.music")) xsgcfg::Set("audio.music", std::to_string(v));
}
void AskAll() {
    if (Mu().all) {
        Send(PM_MUSIC_ALL, 0);
        Sfx(PM_SFX_OK);
        Toast(_("Pieces you have not heard are hidden again."), false);
        return;
    }
    AskYes(_("Unlock every piece?"),
           _("You will hear music from parts of the story you have not reached, up to the ending. You can hide them again at any time."),
           _("Unlock"), [] { Send(PM_MUSIC_ALL, 1); }, true);
}
/* A piece has come to its end: the next one, as repeat and shuffle say */
void GoOn() {
    const PmMusic& m = Mu();
    if (m.ended == g_ended) return;
    g_ended = m.ended;
    if (g_asked < 0 || m.current >= 0) return;
    const std::string r = Repeat();
    Order();
    const int next = r == "one" ? g_asked : Step(g_asked, 1, r == "all");
    if (next >= 0) Play(next);
    else g_asked = -1;
}

/* ------------------------------------------------------------- drawing */
/* The level, louder than -48 dB, as 0..1 */
float Loud(int peak) {
    if (peak <= 0) return 0;
    return std::clamp((20.0f * std::log10(float(peak) / 32767.0f) + 48.0f) / 48.0f, 0.0f, 1.0f);
}
void History() {
    const PmMusic& m = Mu();
    g_peak = std::max(g_peak, m.current >= 0 && !m.paused ? Loud(std::max(m.level[0], m.level[1])) : 0.0f);
    if (ui.t - g_step < 1.0 / 24) return;
    g_step = ui.t;
    std::copy(g_hist + 1, g_hist + kHist, g_hist);
    g_hist[kHist - 1] = g_peak;
    g_peak = 0;
}
/* A row of bars from the level of the last three seconds, mirrored about the middle: the newest at the right, brightest */
void Visual(const R& r, bool playing) {
    Fill(r, c::kWell, 12);
    const float lvl = Ease(Key("music.lvl"), g_hist[kHist - 1], 6);
    Glow(r.cx(), r.cy(), r.w * (0.32f + 0.18f * lvl), r.h * (0.42f + 0.25f * lvl), Fade(c::kGold, 0.05f + 0.12f * lvl));
    const R in = r.in(26, 22);
    const float step = in.w / float(kHist), bw = std::max(2.0f, step - 4);
    for (int i = 0; i < kHist; ++i) {
        const float v = Ease(Key("music.bar", i), g_hist[i], 14);
        const float h = std::max(3.0f, v * in.h * 0.92f);
        const float age = float(i) / float(kHist - 1);
        Round({in.x + float(i) * step + (step - bw) / 2, in.cy() - h / 2, bw, h}, Fade(c::kGold, 0.10f + 0.62f * age * age), bw / 2);
    }
    if (!playing) Icon(kIcoL, ic::kWaves, r.cx(), r.cy(), Fade(c::kText3, 0.55f));
}

void PieceRow(int i, const R& r, Look l) {
    const PmMusic& m = Mu();
    const PmMusicPiece& p = m.pieces[i];
    const R q = r.in(0, 3);
    if (l == kPlain) Fill(q, Fade(c::kRaised, 0.35f), 12);
    Slab(q, l, 12);
    const bool now = m.current == i;
    if (now && !m.paused) {     // a small level meter in place of its number
        for (int k = 0; k < 3; ++k) {
            const float v = Ease(Key("music.row", k), g_hist[kHist - 1 - k * 5], 12), h = 8 + 22 * v;
            Round({q.x + 22 + float(k) * 9, q.cy() - h / 2, 6, h}, l == kFocus ? c::kInk : c::kGold, 3);
        }
    } else if (now) {
        Icon(kIcoS, ic::kPause, q.x + 34, q.cy(), l == kFocus ? c::kInk : c::kGold);
    } else {
        char n[8];
        std::snprintf(n, sizeof n, "%d", i + 1);
        Text(kNum, q.x + 34, q.cy(), Ink2Of(l, p.open != 0), n, kC);
    }
    float right = q.r() - 18;
    if (!p.open) {
        Icon(kIcoS, ic::kLock, right - 12, q.cy(), Ink2Of(l, false));
        right -= 40;
    } else if (p.length_ms > 0) {
        right -= Text(kLabel, right, q.cy(), Ink2Of(l), Time(p.length_ms).c_str(), kRt) + 16;
    }
    const float x = q.x + 68, w = right - x;
    Text(kRow, x, q.y + 25, now && l != kFocus ? c::kGold : InkOf(l, p.open != 0), Title(p).c_str(), kL, w);
    Text(kLabel, x, q.b() - 22, Ink2Of(l, p.open != 0), Sub(p, i + 1).c_str(), kL, w);
}

/* Previous / next: a triangle against a bar */
void SkipMark(float cx, float cy, float s, int way, ImU32 col) {
    const float d = float(way);
    Tri({cx - d * s * 0.45f, cy - s * 0.55f}, {cx - d * s * 0.45f, cy + s * 0.55f}, {cx + d * s * 0.45f, cy}, col);
    Fill({way > 0 ? cx + s * 0.45f : cx - s * 0.45f - s * 0.16f, cy - s * 0.55f, s * 0.16f, s * 1.1f}, col);
}
/* A round transport button; true when it was clicked */
bool RoundButton(float cx, float cy, float rad, bool focus, bool strong, int what, bool paused) {
    const R box{cx - rad, cy - rad, rad * 2, rad * 2};
    const bool over = Over(box);
    const float lit = Ease(Key("music.tb", what), focus ? 1.0f : over ? 0.5f : 0.0f, 20);
    const ImU32 ground = focus ? c::kGold : strong ? Mix(c::kRaised, c::kGold, 0.18f + 0.2f * lit) : Mix(c::kRaised, c::kText3, 0.25f * lit);
    Disc(cx, cy, rad, ground);
    Ring(cx, cy, rad, focus ? c::kGold : Fade(c::kText, 0.10f + 0.25f * lit), 2);
    const ImU32 ink = focus ? c::kInk : c::kText;
    if (what == kPlayPause) Icon(kIcoM, paused ? ic::kPlay : ic::kPause, cx + (paused ? 2 : 0), cy, ink);
    else SkipMark(cx, cy, rad * 0.5f, what == kFwd1 ? 1 : -1, ink);
    return Clicked(box);
}
/* A pill with an icon, a label and whether it is on; true when it was clicked */
bool Pill(const R& r, const char* icon, const char* label, bool on, bool focus) {
    const Look l = focus ? kFocus : Over(r) ? kHover : kPlain;
    if (l != kFocus) Fill(r, c::kRaised, 9);
    Slab(r, l);
    Icon(kIcoS, icon, r.x + 26, r.cy(), on ? (l == kFocus ? c::kInk : c::kGold) : Ink2Of(l));
    Text(kLabel, r.x + 48, r.cy(), on ? InkOf(l) : Ink2Of(l), label, kL, r.w - 60);
    return Clicked(r);
}

/* The piece that plays (or the one chosen, while none does), and the controls */
void Player(const R& r) {
    const PmMusic& m = Mu();
    const int shown = m.current >= 0 ? m.current : std::clamp(g_list.sel, 0, m.n - 1);
    const PmMusicPiece& p = m.pieces[shown];
    const bool playing = m.current >= 0 && !m.paused;
    Panel(r);
    R in = r.in(30, 26);
    Visual(in.top(std::floor(std::clamp(in.h * 0.30f, 150.0f, 250.0f)), 24), playing);

    // what it is
    Text(kLabel, in.x, in.y + 10, m.current >= 0 ? c::kGold : c::kText3, m.current < 0 ? _("CHOSEN") : m.paused ? _("PAUSED") : _("NOW PLAYING"));
    in.top(30);
    const float th = Para(kHead, in.x, in.y, in.w, p.open ? c::kText : c::kText3, Title(p).c_str(), 2);
    in.top(th + 4);
    Text(kRow, in.x, in.y + 16, c::kText2, Sub(p, shown + 1).c_str(), kL, in.w);
    in.top(36);
    std::string by = p.open && p.by[0] ? TS("Music by %s", p.by) : "";
    if (p.open && p.loops >= 0) by += std::string(by.empty() ? "" : "  \xc2\xb7  ") + (p.loops ? _("Goes round until stopped") : _("Plays once"));
    Text(kLabel, in.x, in.y + 12, c::kText3, by.c_str(), kL, in.w);
    in.top(40);

    // where it is
    const R time = in.top(54, 14);
    const bool now = m.current == shown;
    const int ms = now ? m.elapsed_ms : 0, len = p.length_ms;
    float t = 0;
    if (now && len > 0) t = m.round > 1 ? std::fmod(float(ms) / float(len), 1.0f) : std::min(1.0f, float(ms) / float(len));
    const R track{time.x, time.y + 8, time.w, 6};
    Round(track, IM_COL32(255, 255, 255, 30), 3);
    const float shown_t = Ease(Key("music.t"), t, now ? 30.0f : 10.0f);
    Round({track.x, track.y, track.w * shown_t, track.h}, c::kGold, 3);
    if (now) Disc(track.x + track.w * shown_t, track.cy(), 7, c::kText);
    Text(kLabel, time.x, time.b() - 14, c::kText2, Time(ms).c_str());
    std::string right = len > 0 ? Time(len) : p.open ? "-:--" : "";
    if (now && p.loops > 0) {
        const std::string round = m.fading ? TS("Round %d, fading out", m.round) : TS("Round %d", m.round);
        right = len > 0 ? round + "  \xc2\xb7  " + right : round;
    }
    Text(kLabel, time.r(), time.b() - 14, c::kText2, right.c_str(), kRt);

    // the transport
    const R row = in.top(108, 16);
    const float cx = row.cx(), cy = row.cy();
    const bool pad = g_col == kControls;
    if (RoundButton(cx - 120, cy, 34, pad && g_ctl == kBack1, false, kBack1, true)) g_col = kControls, g_ctl = kBack1, Previous();
    if (RoundButton(cx, cy, 46, pad && g_ctl == kPlayPause, true, kPlayPause, !playing)) g_col = kControls, g_ctl = kPlayPause, PlayPause();
    if (RoundButton(cx + 120, cy, 34, pad && g_ctl == kFwd1, false, kFwd1, true)) g_col = kControls, g_ctl = kFwd1, Next();

    // how it goes on
    R ways = in.top(52, 16);
    const std::string rep = Repeat();
    const std::string rep_label = rep == "one" ? _("Repeat this piece") : rep == "off" ? _("Repeat off") : _("Repeat all");
    const float gap = 12, pw = std::floor((ways.w - 2 * gap) / 3);
    if (Pill(ways.left(pw, gap), ic::kArrowsClockwise, rep_label.c_str(), rep != "off", pad && g_ctl == kRepeat)) g_col = kControls, g_ctl = kRepeat, TurnRepeat();
    if (Pill(ways.left(pw, gap), ic::kSwap, Shuffle() ? _("Shuffle on") : _("Shuffle off"), Shuffle(), pad && g_ctl == kShuffle))
        g_col = kControls, g_ctl = kShuffle, Toggle("audio.music_shuffle");
    if (Pill(ways, ic::kWaves, _("Fade out after 2 rounds"), FadeOut(), pad && g_ctl == kFade)) g_col = kControls, g_ctl = kFade, TurnFade();

    // the volume: the game's music volume, as in System
    const R vol = in.top(52);
    const bool vf = pad && g_ctl == kVolume;
    const Look vl = vf ? kFocus : Over(vol) ? kHover : kPlain;
    if (vl != kFocus) Fill(vol, c::kRaised, 9);
    Slab(vol, vl);
    const int v = xsgcfg::GetInt("audio.music");
    Icon(kIcoS, ic::kSpeakerHigh, vol.x + 26, vol.cy(), Ink2Of(vl));
    Text(kLabel, vol.x + 48, vol.cy(), InkOf(vl), _("Music volume"));
    char pc[16];
    if (v) std::snprintf(pc, sizeof pc, "%d%%", v);
    else std::snprintf(pc, sizeof pc, "%s", _("Muted"));
    Text(kLabel, vol.r() - 18, vol.cy(), InkOf(vl), pc, kRt);
    const R bar{vol.x + 210, vol.cy() - 3, vol.w - 210 - 96, 6};
    const float vt = Ease(Key("music.vol"), float(v) / 100.0f, 30);
    Round(bar, vf ? Fade(c::kInk, 0.25f) : IM_COL32(255, 255, 255, 34), 3);
    Round({bar.x, bar.y, bar.w * vt, bar.h}, vf ? c::kInk : c::kGold, 3);
    Disc(bar.x + bar.w * vt, bar.cy(), vf ? 10 : 8, vf ? c::kInk : c::kText);
    if (Clicked(R{bar.x - 10, vol.y, bar.w + 20, vol.h})) g_drag = true, g_col = kControls, g_ctl = kVolume;
    if (!ui.nav.held) g_drag = false;
    if (g_drag) Volume(int(std::lround(std::clamp((ui.nav.mouse.x - bar.x) / bar.w, 0.0f, 1.0f) * 20)) * 5);

    if (in.h > LineH(kLabel) && !p.open)
        Para(kLabel, in.x, in.y + 14, in.w, c::kText3, _("Hear it in the story first, or unlock every piece."), int(in.h / LineH(kLabel)));
}

void Reveal(List& l, const R& area, float row_h) {
    const float y = float(l.sel) * row_h;
    l.target = std::max(0.0f, y - (area.h - row_h) * 0.5f);
}

/* The keys and the pad on the controls */
void ControlsInput() {
    const int row = kRowOf[g_ctl];
    const int first = row == 0 ? kBack1 : row == 1 ? kRepeat : kVolume, last = row == 0 ? kFwd1 : row == 1 ? kFade : kVolume;
    if (g_ctl == kVolume && (Hit(kLeft) || Hit(kRight))) {
        Volume(xsgcfg::GetInt("audio.music") + (Hit(kRight) ? 5 : -5));
        Sfx(PM_SFX_MOVE);
    } else if (Hit(kLeft)) {
        if (g_ctl > first) --g_ctl;
        else g_col = kPieces;
        Sfx(PM_SFX_MOVE);
    } else if (Hit(kRight) && g_ctl < last) {
        ++g_ctl;
        Sfx(PM_SFX_MOVE);
    }
    if (Hit(kUp) && row > 0) g_ctl = row == 2 ? kShuffle : g_ctl - 3, Sfx(PM_SFX_MOVE);
    else if (Hit(kDown) && row < 2) g_ctl = row == 1 ? kVolume : g_ctl + 3, Sfx(PM_SFX_MOVE);
    if (Hit(kOk)) {
        Eat();
        switch (g_ctl) {
        case kBack1: Previous(); break;
        case kPlayPause: PlayPause(); break;
        case kFwd1: Next(); break;
        case kRepeat: TurnRepeat(); break;
        case kShuffle: Toggle("audio.music_shuffle"); break;
        case kFade: TurnFade(); break;
        default: break;
        }
    }
    if (Back()) g_col = kPieces, Eat();
}

}  // namespace

void MusicLeave(bool tell) {
    if (tell && (Mu().current >= 0 || g_asked >= 0)) Send(PM_MUSIC_STOP, 0);
    g_asked = -1;
    g_here = false;
}

void PageMusic(const R& body, const R& head) {
    const PmMusic& m = Mu();
    if (!m.n) return;
    if (Entered() || !g_here) {
        g_list = List();
        g_list.sel = std::max(0, m.current);
        g_col = kPieces;
        g_ctl = kPlayPause;
        g_ended = m.ended;
        g_order_of = ~0u;
        std::fill(g_hist, g_hist + kHist, 0.0f);
        g_reveal = true;
    }
    g_here = true;
    char say[128];
    TF(say, sizeof say, "%d of %d pieces heard. The music of cutscenes and movies plays with them, under Scenes.", m.n_heard, m.n);
    Text(kRow, head.x, head.cy() + 8, c::kText2, say, kL, head.w);
    Order();
    History();
    GoOn();

    R b = body;
    const R left = b.left(std::floor(std::clamp(b.w * 0.42f, 460.0f, 700.0f)), 20);
    Panel(left);
    const R list = left.in(12, 10);
    const float row_h = 84;
    if (g_reveal) Reveal(g_list, list, row_h);
    g_reveal = false;
    int hit = ListRun(g_list, list, row_h, m.n, g_col == kPieces, [](int i, const R& r, Look l) { PieceRow(i, r, l); });
    if (g_list.clicked) g_col = kPieces;
    if (g_list.clicked && m.current >= 0 && g_list.sel != m.current) hit = g_list.sel;   // the player shows what plays, not the row: a click plays it
    if (hit >= 0) {
        Eat();
        if (hit == m.current) PlayPause();
        else Play(hit);
    } else if (g_col == kPieces && Hit(kRight)) {
        g_col = kControls;
        g_ctl = kPlayPause;
        Sfx(PM_SFX_MOVE);
        Eat();
    }
    if (g_col == kControls) ControlsInput();

    Player(b);

    if (Hit(kAlt2)) { Eat(); PlayPause(); }
    if (Hit(kPrev)) { Eat(); Previous(); }
    if (Hit(kNext)) { Eat(); Next(); }
    if (Hit(kAlt)) { Eat(); AskAll(); }
    const bool sel_now = g_list.sel == m.current;
    if (g_col == kPieces) Hint(kOk, sel_now ? (m.paused ? _("Resume") : _("Pause")) : _("Play"));
    else Hint(kOk, _("Choose"));
    // On the playing row Enter already says it; one prompt per action.
    if (m.current >= 0 && !(g_col == kPieces && sel_now)) Hint(kAlt2, m.paused ? _("Resume") : _("Pause"));
    Hint(kPrev, _("Previous piece"));
    Hint(kNext, _("Next piece"));
    Hint(kAlt, m.all ? _("Hide unheard pieces") : _("Unlock every piece"));
    if (g_col == kControls) Hint(kBack, _("Back"));
}

}  // namespace pcui
