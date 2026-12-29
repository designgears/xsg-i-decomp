/* RetroAchievements in the native PC UI (port/docs/ACHIEVEMENTS.md): the unlock notice over the game, the login, and
 * the set on the Progress page.  What it shows is the client's, published by the game (ach_shared.h). */
#include "ach.h"

#include "app.h"
#include "clear.h"

#include "../menu/cfg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <iterator>
#include <memory>
#include <string>

namespace pcui {
namespace {

/* ------------------------------------------------------------- the state */
std::unique_ptr<AchState> g_now(new AchState());
double g_copied = -1;

/* ------------------------------------------------------------- notices */
struct Shown { AchNotice n; double t = -1; };
std::deque<Shown> g_notes;
uint32_t g_seen;
bool g_seen_set;

float Life(const AchNotice& n) { return n.kind == ACH_NOTE_MASTERY ? 7.0f : n.kind == ACH_NOTE_UNLOCK ? 5.5f : 4.0f; }

void Take(double now) {
    AchShared* sh = AchShm();
    if (!sh) return;
    AchNetPoll();
    const uint32_t w = __atomic_load_n(&sh->notice_w, __ATOMIC_ACQUIRE);
    if (!g_seen_set) g_seen = w, g_seen_set = true;     // a renderer started anew does not show the old ones again
    if (w - g_seen > ACH_NOTICES) g_seen = w - ACH_NOTICES;
    for (; g_seen != w; ++g_seen) {
        Shown s;
        s.n = sh->notice[g_seen % ACH_NOTICES];
        s.n.title[sizeof s.n.title - 1] = s.n.text[sizeof s.n.text - 1] = s.n.badge[sizeof s.n.badge - 1] = 0;
        if (s.n.badge[0]) AchBadge(s.n.badge);          // it is on its way while the ones before it show
        if (g_notes.size() < 6) g_notes.push_back(s);
    }
    if (S().core.screen != PM_SCREEN_NONE) {           // over a menu it would cover the tabs: it waits, and starts again after
        if (!g_notes.empty()) g_notes.front().t = -1;
        return;
    }
    if (!g_notes.empty() && g_notes.front().t < 0) g_notes.front().t = now;
    while (!g_notes.empty() && now - g_notes.front().t > Life(g_notes.front().n)) {
        g_notes.pop_front();
        if (!g_notes.empty()) g_notes.front().t = now;
    }
}

/* A badge, or its place while it comes */
void BadgeAt(const char* url, const R& r, const char* icon, bool dim) {
    const Picture p = AchBadge(url);
    if (p.tex) {
        Image(p.tex, r, {0, 0}, {1, 1}, dim ? IM_COL32(150, 150, 150, 255) : IM_COL32_WHITE, 6);
        return;
    }
    Fill(r, c::kWell, 6);
    IconAt(icon, r.cx(), r.cy(), r.w * 0.5f, c::kText3);
}

std::string Date(uint32_t t) {
    char b[96] = "";
    const time_t tt = time_t(t);
    if (const struct tm* p = t ? std::localtime(&tt) : nullptr)   // TR: when an achievement unlocked: year, month, day, hour, minute ("%3$02d.%2$02d.%1$d %4$02d:%5$02d")
        TF(b, sizeof b, "%d-%02d-%02d %02d:%02d", p->tm_year + 1900, p->tm_mon + 1, p->tm_mday, p->tm_hour, p->tm_min);
    return b;
}

std::string Points(uint32_t n) { return TNS(n, "%s point", "%s points", Group(n).c_str()); }

/* ------------------------------------------------------------- the Progress page */
List g_list;

bool Hidden(const AchRow& a) { return a.state == ACH_ROW_LOCKED && !xsgcfg::GetBool("game.progress_show_all"); }

void ListRow(const AchRow& a, const R& r, Look l) {
    const R q = r.in(0, 2);
    Slab(q, l);
    const bool got = a.state == ACH_ROW_UNLOCKED;
    BadgeAt(got ? a.badge : a.badge_locked, {q.x + 12, q.cy() - 24, 48, 48}, a.state == ACH_ROW_UNSUPPORTED ? ic::kWarning : ic::kStar, false);
    const float pw = Text(kNum, q.r() - 18, q.cy() - 11, l == kFocus ? c::kInk : got ? c::kGold : c::kText2, Group(a.points).c_str(), kRt);
    Text(kRow, q.x + 76, q.cy() - 11, InkOf(l, a.state != ACH_ROW_UNSUPPORTED), Hidden(a) ? _("Locked achievement") : a.title, kL, q.w - 76 - pw - 40);
    std::string sub = got ? TS("Unlocked %s", Date(a.unlocked_at).c_str()) : a.state == ACH_ROW_UNSUPPORTED ? _("Cannot be unlocked in this version") : a.progress;
    Text(kMicro, q.x + 76, q.cy() + 17, Ink2Of(l), sub.c_str(), kL, q.w - 100);
}

void Detail(R d, const AchRow& a) {
    const bool got = a.state == ACH_ROW_UNLOCKED;
    const R top = d.top(128, 22);
    BadgeAt(got ? a.badge : a.badge_locked, {top.x, top.y, 128, 128}, ic::kStar, false);
    const float x = top.x + 156;
    Text(kHead, x, top.y + 30, c::kText, Hidden(a) ? _("Locked achievement") : a.title, kL, top.r() - x);
    Text(kNum, x, top.y + 76, got ? c::kGold : c::kText2, Points(a.points).c_str());
    const char* state = got ? _("Unlocked") : a.state == ACH_ROW_UNSUPPORTED ? _("Cannot be unlocked in this version") : _("Locked");
    Text(kLabel, x, top.y + 110, a.state == ACH_ROW_UNSUPPORTED ? c::kWarn : c::kText2, state);
    if (Hidden(a)) {
        d.top(Para(kBody, d.x, d.y, d.w, c::kText3, _("Its description is hidden until you unlock it, or choose Show everything.")) + 20);
        return;
    }
    d.top(Para(kBody, d.x, d.y, d.w, c::kText, a.text) + 24);
    if (a.permille >= 0 && !got) {
        const R bar = d.top(30, 16);
        Text(kLabel, bar.x, bar.y + 8, c::kText2, a.progress);
        Bar({bar.x, bar.b() - 8, bar.w, 8}, Key("ach progress", int(a.id)), float(a.permille), 1000, c::kGold);
    }
    if (got) Text(kLabel, d.x, d.top(30).cy(), c::kText2, TS("On %s", Date(a.unlocked_at).c_str()).c_str());
    if (a.state == ACH_ROW_UNSUPPORTED)
        Para(kBody, d.x, d.y, d.w, c::kText3, _("This port can't track it yet, so it can't be unlocked here."));
}

}  // namespace

const AchState& AchNow() {
    AchShared* sh = AchShm();
    if (!sh || g_copied == ui.t) return *g_now;
    g_copied = ui.t;
    for (int tries = 0; tries < 3; ++tries) {           // a seqlock: odd while the game writes
        const uint32_t s0 = __atomic_load_n(&sh->state.seq, __ATOMIC_ACQUIRE);
        if (s0 & 1) continue;
        if (s0 == g_now->seq) return *g_now;
        std::unique_ptr<AchState> c(new AchState());
        std::memcpy(static_cast<void*>(c.get()), const_cast<const AchState*>(&sh->state), sizeof(AchState));
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&sh->state.seq, __ATOMIC_RELAXED) != s0) continue;
        c->seq = s0;
        c->rows = std::min<uint32_t>(c->rows, ACH_ROWS);
        g_now = std::move(c);
        break;
    }
    return *g_now;
}

bool AchOn() { return xsgcfg::GetBool("achievements.enabled"); }

void AchLogin() {
    AchShared* sh = AchShm();
    if (!sh) return;
    const std::string site = sh->host[0] ? std::string(sh->host) : "retroachievements.org";
    AskField(_("Log in to RetroAchievements"), TS("Your user name at %s.", site.c_str()), _("Next"), false, 63, [site](const std::string& name) {
        if (name.empty()) return;
        AskField(TS("Password for %s", name.c_str()),
                 TS("Sent once to %s, which answers with a login token. Only your name and that token are kept on this PC; "
                 "the password is stored nowhere.", site.c_str()),
                 _("Log in"), true, 255, [name](const std::string& pass) {
                     AchShared* s = AchShm();
                     if (!s || pass.empty()) return;
                     AchCmd& k = s->cmd;
                     std::memset(k.pass, 0, sizeof k.pass);
                     std::snprintf(k.user, sizeof k.user, "%s", name.c_str());
                     std::memcpy(k.pass, pass.data(), std::min(pass.size(), sizeof k.pass - 1));
                     k.op = ACH_CMD_LOGIN;
                     __atomic_store_n(&k.seq, k.seq + 1, __ATOMIC_RELEASE);
                     Toast(_("Logging in…"), false);
                 });
    });
}

void AchLogout() {
    AskYes(_("Log out of RetroAchievements?"), _("The login token on this PC is deleted. Achievements are not unlocked again until you log in."), _("Log out"), [] {
        AchShared* s = AchShm();
        if (!s) return;
        s->cmd.op = ACH_CMD_LOGOUT;
        __atomic_store_n(&s->cmd.seq, s->cmd.seq + 1, __ATOMIC_RELEASE);
    });
}

std::string AchAccount() {
    const AchState& a = AchNow();
    switch (a.status) {
    case ACH_ST_OFF: return AchOn() ? _("Starting…") : C_("achievements status", "Off");   // TR: the connection's state, not a switch
    case ACH_ST_LOGIN: return _("Not logged in");
    case ACH_ST_LOGGING_IN: return _("Logging in…");
    case ACH_ST_OFFLINE: return a.user[0] ? TS("%s, offline", a.user) : std::string(_("Offline"));
    default: return a.score ? TS("%s, %s", a.user, Points(a.score).c_str()) : std::string(a.user);
    }
}

std::string AchSummary() {
    const AchState& a = AchNow();
    switch (a.status) {
    case ACH_ST_LOADING: return _("Loading the set…");
    case ACH_ST_NO_SET: return _("No set for this disc");
    case ACH_ST_ACTIVE: {
        std::string s = TS("%s of %s unlocked, %s of %s", Group(a.unlocked).c_str(), Group(a.total).c_str(), Group(a.points_unlocked).c_str(), Points(a.points).c_str());
        if (a.pending) s += TNS(a.pending, ", %s unlock not sent yet", ", %s unlocks not sent yet", Group(a.pending).c_str());
        if (a.idle == ACH_IDLE_TEST) s += _(" (waiting: a test room)");
        else if (a.idle == ACH_IDLE_THEATER) s += _(" (waiting: the Theater)");
        else if (a.idle == ACH_IDLE_CHEATS) s += _(" (paused: this game has used cheats)");
        else if (a.idle == ACH_IDLE_RANDOM) s += _(" (paused: a randomized game)");
        else if (a.idle == ACH_IDLE_NGPLUS) s += _(" (paused: New Game+)");
        else if (a.idle == ACH_IDLE_EASY) s += _(" (paused: difficulty easier than Original)");
        return s;
    }
    default: return "";
    }
}

bool AchNoticeUp(double now) {
    Take(now);
    return !g_notes.empty() && g_notes.front().t >= 0;
}

void AchNoticeDraw() {
    AchBadgesPump();
    if (g_notes.empty() || g_notes.front().t < 0) return;
    const AchNotice& n = g_notes.front().n;
    const float w = std::clamp(std::max(TextW(kRowB, n.title), TextW(kLabel, n.text)) + 220, 560.0f, 900.0f);
    // the top's middle; in a fight the party's cards may reach there: the right corner, or the right side under the cards
    constexpr float kTops[] = {34, 34, 272, 350};       // (272: under the banner with an attack's name)
    R spots[std::size(kTops)];
    for (size_t i = 0; i < std::size(kTops); ++i) spots[i] = {i ? ui.W - ui.side - w : (ui.W - w) * 0.5f, kTops[i], w, 112};
    const Place p = Clear(Key("clear achievement"), spots, int(std::size(kTops)), true);
    if (p.held) g_notes.front().t = ui.t;       // over a subtitle it waits, and then shows for its whole time
    const float age = float(ui.t - g_notes.front().t), life = Life(n);
    const float in = ui.motion ? Out(std::min(1.0f, age / 0.32f)) : 1.0f, out = std::clamp((life - age) / 0.35f, 0.0f, 1.0f);
    const float keep = ui.a;
    ui.a *= std::min(in, out) * p.show;
    const bool unlock = n.kind == ACH_NOTE_UNLOCK, mastery = n.kind == ACH_NOTE_MASTERY, bad = n.kind == ACH_NOTE_ERROR;
    const ImU32 col = bad ? c::kWarn : unlock || mastery ? c::kGold : c::kPoints;
    const R r{spots[p.at].x, spots[p.at].y + (1 - in) * -24, w, 112};
    Fill(r, IM_COL32(17, 25, 42, 246), 14);
    Edge(r, 14);
    Fill({r.x, r.y, 5, r.h}, col);
    GradH({r.x + 5, r.y, 200, r.h}, Fade(col, 0.18f), Fade(col, 0));
    if (unlock && ui.motion && age < 0.9f) Glow(r.x + 72, r.cy(), 90, 70, Fade(col, 0.5f * (1 - age / 0.9f)));   // the badge lands
    const R badge{r.x + 26, r.cy() - 40, 80, 80};
    if (n.badge[0]) BadgeAt(n.badge, badge, ic::kStar, false);
    else Fill(badge, c::kWell, 6), Icon(kIcoL, mastery ? ic::kCrown : bad ? ic::kWarning : ic::kStar, badge.cx(), badge.cy(), col);
    const float x = badge.r() + 22, tw = r.r() - 24 - x;
    const char* what = unlock ? _("ACHIEVEMENT UNLOCKED") : mastery ? _("SET MASTERED") : _("RETROACHIEVEMENTS");
    Text(kMicro, x, r.y + 26, col, what);
    if (unlock && n.points) Text(kNum, r.r() - 24, r.y + 26, col, Points(n.points).c_str(), kRt);
    Text(kRowB, x, r.y + 58, c::kText, n.title, kL, tw);
    Text(kLabel, x, r.y + 88, c::kText2, n.text, kL, tw);
    ui.a = keep;
}

void AchProgress(const R& body) {
    const AchState& a = AchNow();
    if (a.status != ACH_ST_ACTIVE || !a.rows) {
        const char* why = a.status == ACH_ST_LOGIN || a.status == ACH_ST_OFF ? _("Log in under Settings, Achievements.")
                        : a.status == ACH_ST_LOGGING_IN || a.status == ACH_ST_READY || a.status == ACH_ST_LOADING ? _("Loading the set…")
                        : a.message[0] ? a.message : _("No achievements to show.");
        Panel(body);
        Empty(body, ic::kStar, why);
        return;
    }
    R b = body;
    const R left = b.left(std::floor(b.w * 0.44f), 24);
    Panel(left);
    Panel(b);
    const R in = left.in(12, 10);
    ListRun(g_list, in, 78, int(a.rows), true, [&](int i, const R& r, Look l) { ListRow(a.row[i], r, l); });
    g_list.sel = std::clamp(g_list.sel, 0, int(a.rows) - 1);
    R d = b.in(36, 26);
    const R foot = {d.x, d.b() - 64, d.w, 64};
    d.h -= 80;
    Detail(d, a.row[g_list.sel]);
    Line(foot.x, foot.y, foot.r(), foot.y, c::kLine);
    Text(kLabel, foot.x, foot.y + 22, c::kText2, TS("%s - %s", a.user, AchSummary().c_str()).c_str(), kL, foot.w);
    if (a.presence[0]) Text(kMicro, foot.x, foot.y + 50, c::kText3, a.presence, kL, foot.w);
}

}  // namespace pcui
