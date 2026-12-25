/* The native PC UI: nothing covers what is said.  See clear.h. */
#include "clear.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace pcui {
namespace {

constexpr float kGap = 12;      // units kept free between the text and an overlay
constexpr float kCalm = 0.5f;   // seconds the text must have been gone before an overlay sent away comes back
constexpr float kGo = 0.1f, kCome = 0.25f;     // seconds to go, and to come back

/* What was said this frame and the one before: the minimap is drawn before the text, and a frame late it still knows */
struct Spoken {
    int frame = -1;
    std::vector<R> now, before;
} g_said;

void Turn() {
    const int f = ImGui::GetFrameCount();
    if (f == g_said.frame) return;
    g_said.before.swap(g_said.now);
    g_said.now.clear();
    if (f != g_said.frame + 1) g_said.before.clear();
    g_said.frame = f;
}

bool Meets(const R& r) {
    for (const std::vector<R>* list : {&g_said.now, &g_said.before})
        for (const R& s : *list)
            if (r.x < s.r() + kGap && s.x < r.r() + kGap && r.y < s.b() + kGap && s.y < r.b() + kGap) return true;
    return false;
}

struct State {
    int frame = -1;     // the last frame it asked: one that did not ask last frame comes up anew
    int at = 0;
    float show = 1, calm = 0;
    bool away = false;  // sent away (or kept back) by text: it comes back slowly
};
std::unordered_map<uint64_t, State> g_states;

int FirstFree(const R* spots, int n) {
    for (int i = 0; i < n; ++i)
        if (!Meets(spots[i])) return i;
    return -1;
}

}  // namespace

void Said(const R& r) {
    Turn();
    g_said.now.push_back(r);
}

Place Clear(uint64_t key, const R* spots, int n) {
    Turn();
    State& s = g_states[key];
    const int f = g_said.frame;
    if (s.frame != f - 1 && s.frame != f) {     // coming up: the first free place, or it waits
        const int free = FirstFree(spots, n);
        s.at = std::max(free, 0);
        s.away = free < 0;
        s.show = s.away ? 0 : 1;
        s.calm = 0;
    } else if (s.away && s.show <= 0) {         // away: it may come back at another of its places
        const int free = FirstFree(spots, n);
        if (free >= 0) s.at = free;
    }
    s.frame = f;
    const bool free = !Meets(spots[s.at]);
    s.calm = free ? s.calm + ui.dt : 0;
    if (!free) s.away = true;
    if (!free) s.show = ui.motion ? std::max(0.0f, s.show - ui.dt / kGo) : 0;
    else if (s.away && s.calm >= kCalm) s.show = ui.motion ? std::min(1.0f, s.show + ui.dt / kCome) : 1;
    if (s.show >= 1) s.away = false;
    return {s.at, Smooth(s.show), s.away};
}

}  // namespace pcui
