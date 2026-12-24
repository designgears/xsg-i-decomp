/* What was said: every line of dialogue and every subtitle of this session, to read again.  See hud.h.
 *
 * L1 or the wheel opens it while somebody talks; the game stands still meanwhile (XSG_GPU_HOLD_LOG). */
#include "hud.h"

#include "../pcui/app.h"
#include "../pcui/icons.h"
#include "../pcui/pcui.h"
#include "gpu_ipc.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>

namespace xsgui {
using namespace pcui;

namespace {

constexpr size_t kKeep = 400;

struct Said {
    std::string name;
    std::vector<std::string> line;
    float w = 0, h = 0;                // laid out for this width
};
std::deque<Said> g_said;

/* What each window showed last: a text that types on, or scrolls, goes on in the same entry */
struct Slot {
    std::string name;
    std::vector<std::string> line;
    int entry = -1;                    // counted from the first one ever (g_first)
} g_slot[HUD_WINS + 1];
int g_first;                           // the number of g_said's first

bool g_up;
double g_up_t;
float g_scroll, g_to;                  // from the end, units
bool g_opened;

/* `was` typed on.  Its end may have become a button since ("R2" -> "R2 Button", hud.c named_buttons). */
bool Goes(const std::string& now, const std::string& was) {
    const size_t n = was.size() > 6 ? was.size() - 6 : was.size();
    return now.compare(0, n, was, 0, n) == 0;
}

void Take(Slot& at, const std::string& name, const std::vector<std::string>& now) {
    const std::vector<std::string>& was = at.line;
    if (now.empty()) { at = Slot(); return; }
    if (at.entry >= g_first && name == at.name && now == was) return;
    // the first line of `was` that is still there: the text has scrolled by that many
    size_t gone = was.size();
    if (at.entry >= g_first && name == at.name)
        for (size_t s = 0; s < was.size(); ++s) {
            bool same = true;
            for (size_t i = s; same && i < was.size(); ++i)
                same = i - s < now.size() && (i + 1 == was.size() ? Goes(now[i - s], was[i]) : now[i - s] == was[i]);
            if (same) { gone = s; break; }
        }
    if (gone == was.size()) {
        g_said.push_back({name, now, 0, 0});
        at.entry = g_first + int(g_said.size()) - 1;
        if (g_said.size() > kKeep) g_said.pop_front(), ++g_first;
    } else {
        Said& e = g_said[size_t(at.entry - g_first)];
        e.line.resize(e.line.size() - std::min(e.line.size(), was.size() - gone));
        e.line.insert(e.line.end(), now.begin(), now.end());
        e.w = 0;
    }
    at.name = name;
    at.line = now;
}

/* The game broke its lines for its own window: they run on here. */
std::string Whole(const Said& e) {
    std::string s;
    for (const std::string& l : e.line) {
        if (!s.empty() && s.back() != ' ') s += ' ';
        s += l;
    }
    return s;
}

constexpr float kName = 38, kGap = 26;

}  // namespace

void LogTake(const HudText& t) {
    for (int i = 0; i < HUD_WINS; ++i) {
        std::vector<std::string> now;
        for (int k = 0; t.win[i].kind && k < t.win[i].n; ++k)
            if (t.win[i].line[k][0]) now.push_back(t.win[i].line[k]);
        Take(g_slot[i], t.win[i].name, now);
    }
}
void LogCaption(const std::string& line) {
    Take(g_slot[HUD_WINS], "", line.empty() ? std::vector<std::string>() : std::vector<std::string>{line});
}

bool LogUp() { return g_up; }
void LogOpen(bool open) {
    if (open == g_up || (open && g_said.empty())) return;
    g_up = open;
    if (!open) return;
    g_scroll = g_to = 0;
    g_opened = true;
    ViewOpen();
}

void LogDraw(const HudFrame& f) {
    ArtPump();
    ViewBegin(f.dl, f.w, f.h, f.fb, f.now);
    if (g_opened) g_opened = false, g_up_t = ui.t;
    ui.a = Smooth(float(ui.t - g_up_t) / 0.14f);
    Fill({0, 0, ui.W, ui.H}, IM_COL32(6, 10, 18, 226));
    const float w = std::min(1080.0f, ui.W - 160), x = (ui.W - w) * 0.5f;
    const R area{x, 122, w, 860};
    Text(kHead, x, 66, c::kText, "Log");
    Line(x, 98, x + w, 98, c::kLine, 1.5f);

    float all = 0;
    for (Said& e : g_said) {
        if (e.w != w) e.w = w, e.h = Para(kRow, 0, 0, w - 24, 0, Whole(e).c_str(), 99, false) + (e.name.empty() ? 0 : kName);
        all += e.h + kGap;
    }
    const float room = std::max(0.0f, all - area.h);
    if (Hit(kUp)) g_to += 90;
    if (Hit(kDown)) g_to -= 90;
    if (Hit(kPrev) || Hit(kPrevSub)) g_to += area.h * 0.8f;
    if (Hit(kNext) || Hit(kNextSub)) g_to -= area.h * 0.8f;
    g_to += ui.nav.wheel * 110;
    const bool past = g_to < -1 && ui.nav.wheel < 0;   // the wheel past the end: back to the game
    g_to = std::clamp(g_to, 0.0f, room);
    g_scroll += (g_to - g_scroll) * (1 - std::exp(-ui.dt * 20));
    if (std::fabs(g_to - g_scroll) < 0.5f) g_scroll = g_to;

    PushClip(area);
    float y = area.b() + g_scroll;     // from the last one up; a short log starts at the top
    if (all < area.h) y = area.y + all;
    for (auto it = g_said.rbegin(); it != g_said.rend() && y > area.y; ++it) {
        const Said& e = *it;
        const float top = y - e.h - kGap;
        if (top < area.b()) {
            float ty = top + kGap * 0.5f;
            const int id = MemberNamed(e.name.c_str());
            if (id) Fill({x, ty + 4, 4, e.h - 8}, Tint(id));
            if (!e.name.empty()) {
                Text(kRowB, x + 24, ty + kName * 0.5f - 2, c::kText2, e.name.c_str(), kL, w - 24);
                ty += kName;
            }
            Para(kRow, x + 24, ty, w - 24, e.name.empty() ? c::kText2 : c::kText, Whole(e).c_str());
        }
        y = top;
    }
    PopClip();
    if (room > 0) {
        const float h = std::max(40.0f, area.h * area.h / all), at = (area.h - h) * (1 - g_scroll / room);
        Fill({x + w + 18, area.y, 4, area.h}, c::kWell);
        Fill({x + w + 18, area.y + at, 4, h}, c::kText3);
    }
    if (room > 0) Hint(kUp, "Scroll");
    Hint(kBack, "Close");
    HintsDraw({x, 1008, w, 44});
    if (Hit(kBack) || Hit(kOk) || past) LogOpen(false);
    End();
}

}  // namespace xsgui
