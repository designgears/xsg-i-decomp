/* The native PC UI: the story's current goal over the field, and the Log's short notes under it (pm_log.h PmLogHud).
 *
 * The game says what the goal is and whether the field is the player's (no event, talk, fight, minigame or window); this
 * decides when to show it: for a few seconds when it changes and after loading ([game] log_goal "change"), small all the
 * time ("always"), and on the Log key in any case.  A show that is due waits for the field.  Top left, under where the
 * fast-forward chip goes (overlay.cpp), clear of the radar and the skip prompt on the right. */
#include "aloud.h"
#include "app.h"
#include "clear.h"
#include "pcui.h"

#include "../menu/cfg.h"
#include "../ui/hud.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>

namespace pcui {
namespace {

constexpr float kTop = 92, kW = 560;   // the card; beside a top-left minimap it moves right (GoalDraw)
constexpr int kTextLines = 6;          // the longest goal texts (158 letters) take five at text size 150
constexpr float kIn = 0.3f, kOut = 0.4f;        // seconds

PmLogHud g_h;
bool g_have, g_first = true;
uint32_t g_goal_seen, g_note_seen;
bool g_goal_due, g_note_due;
double g_goal_t = -100, g_note_t = -100;        // when the card, the note began to show
std::string g_note;
int g_note_kind;
float g_vis;                                    // the field is the player's, eased
float g_x = 0;                                  // the card's left: beside the minimap when that is top left

float GoalLife() { return 5.0f + float(std::strlen(g_h.text)) * 0.03f; }
float NoteLife() { return 4.0f + float(g_note.size()) * 0.04f; }
/* How far a thing shown at t0 for `life` seconds is in, 0..1: comes in, stays, goes */
float Shown(double t0, float life) {
    const float age = float(ui.t - t0);
    if (age < 0 || age > life) return 0;
    if (!ui.motion) return 1;
    return std::min({1.0f, age / kIn, (life - age) / kOut});
}

/* The full card: what to do, and where */
float Card(float y, float k) {
    const float x = g_x - (ui.motion ? (1 - Out(k)) * 24 : 0), tw = kW - 56 - 26;
    const float ph = Para(kBody, 0, 0, tw, 0, g_h.text, kTextLines, false);
    const R r{x, y, kW, 98 + ph + 20};
    const float keep = ui.a;
    ui.a *= k;
    Fill(r, IM_COL32(20, 28, 46, 236), 12);
    Edge(r, 12);
    Fill({r.x, r.y, 4, r.h}, c::kGold);
    Icon(kIcoS, ic::kFlag, r.x + 30, r.y + 30, c::kGold);
    const float lw = Text(kMicro, r.x + 56, r.y + 30, c::kText2, _("Current goal"));
    if (g_h.where[0]) {
        std::string at = g_h.where;
        size_t one = 1;                     // its first letter in capitals, é as well as e (xsg_lang_upper)
        while (one < at.size() && (static_cast<unsigned char>(at[one]) & 0xC0) == 0x80) ++one;
        char cap[16];
        xsg_lang_upper(cap, sizeof cap, at.substr(0, one).c_str());
        at = cap + at.substr(one);
        const float aw = Text(kMicro, r.r() - 22, r.y + 30, c::kText3, at.c_str(), kRt, r.w - 56 - lw - 80);
        Icon(kIcoS, ic::kMapPin, r.r() - 22 - aw - 18, r.y + 30, c::kText3);
    }
    Text(kRowB, r.x + 56, r.y + 68, c::kText, g_h.title, kL, tw);
    Para(kBody, r.x + 56, r.y + 92, tw, c::kText2, g_h.text, kTextLines);
    ui.a = keep;
    return r.h * k;
}

/* [game] log_goal "always": the title alone, quiet */
float Line1(float y, float k) {
    const float w = std::min(kW, TextW(kLabel, g_h.title) + 80);
    const R r{g_x, y, w, 46};
    const float keep = ui.a;
    ui.a *= k * 0.92f;
    Fill(r, IM_COL32(12, 18, 31, 200), 9);
    Fill({r.x, r.y, 3, r.h}, Fade(c::kGold, 0.8f));
    Icon(kIcoS, ic::kFlag, r.x + 26, r.cy(), c::kGold);
    Text(kLabel, r.x + 50, r.cy(), c::kText, g_h.title, kL, r.w - 70);
    ui.a = keep;
    return r.h * k;
}

void Note(float y, float k) {
    const char* icon = g_note_kind == PM_HUD_NOTE_WARN ? ic::kWarning : g_note_kind == PM_HUD_NOTE_SIDE_DONE ? ic::kCheckCircle : ic::kTarget;
    const ImU32 col = g_note_kind == PM_HUD_NOTE_WARN ? c::kWarn : g_note_kind == PM_HUD_NOTE_SIDE_DONE ? c::kUp : c::kText2;
    // up to eight lines: a warning that names finds in two places and an email takes seven at the largest text size
    const float tw = kW - 60 - 24, ph = Para(kBody, 0, 0, tw, 0, g_note.c_str(), 8, false);
    const R r{g_x - (ui.motion ? (1 - Out(k)) * 24 : 0), y, kW, ph + 30};
    const float keep = ui.a;
    ui.a *= k;
    Fill(r, IM_COL32(20, 28, 46, 236), 10);
    Edge(r, 10);
    Fill({r.x, r.y, 4, r.h}, col);
    Icon(kIcoS, icon, r.x + 30, r.y + 15 + LineH(kBody) * 0.5f, col);
    Para(kBody, r.x + 56, r.y + 15, tw, c::kText, g_note.c_str(), 8);
    ui.a = keep;
}

}  // namespace

bool GoalUp(double now) {
    if (!LinkGoal(&g_h)) return false;
    ui.t = now;
    if (g_first) {              // what was there before this UI is not news
        g_first = false;
        g_goal_seen = g_h.goal_serial;
        g_note_seen = g_h.note_serial;
    }
    if (g_h.goal_serial != g_goal_seen) {
        g_goal_seen = g_h.goal_serial;
        g_goal_due = g_h.mode != 0 && g_h.title[0];
    }
    if (g_h.note_serial != g_note_seen) {
        g_note_seen = g_h.note_serial;
        g_note.assign(g_h.note, strnlen(g_h.note, sizeof g_h.note));
        g_note_kind = g_h.note_kind;
        g_note_due = !g_note.empty();
    }
    const bool field = g_h.field && !Active() && !xsgui::MapUp() && !xsgui::HudMinigame();    // not over the large map or a minigame
    if (!field) {               // a show cut short by an event comes again once the field is back
        if (Shown(g_goal_t, GoalLife()) > 0 && now - g_goal_t < GoalLife() - 1.5) g_goal_due = true;
        if (Shown(g_note_t, NoteLife()) > 0 && now - g_note_t < NoteLife() - 1.5) g_note_due = true;
        g_goal_t = g_note_t = -100;
    } else {
        if (g_goal_due) g_goal_t = now, g_goal_due = false, AloudNow(_("Current goal") + std::string(": ") + g_h.title + ". " + g_h.text);
        if (g_note_due) g_note_t = now, g_note_due = false, AloudNow(g_note);
    }
    g_vis = field ? 1 : ui.motion && !xsgui::HudMinigame() ? std::max(0.0f, g_vis - ui.dt / 0.15f) : 0;
    const bool card = Shown(g_goal_t, GoalLife()) > 0, note = Shown(g_note_t, NoteLife()) > 0;
    g_have = g_vis > 0 && (card || note || (g_h.mode == 2 && g_h.title[0]));
    return g_have;
}

bool Exploring() {
    PmLogHud h{};
    return LinkGoal(&h) && h.field && !Active() && !xsgui::MapUp() && !xsgui::HudMinigame() && !xsgui::hud.battle;
}

void GoalShow() {
    if (!g_h.title[0]) return;
    if (Shown(g_goal_t, GoalLife()) > 0 && ui.t - g_goal_t < GoalLife() - kOut) g_goal_t = ui.t - (GoalLife() - kOut);   // again: it goes
    else g_goal_due = true;
}

void GoalDraw() {
    if (!g_have || xsgui::HudMinigame()) return;    // (GoalUp runs before the HUD's poll: a minigame that came this frame)
    const float keep = ui.a;
    ui.a *= g_vis;
    R map;
    const bool beside = xsgui::MinimapShown(&map) && map.x < ui.side + kW && map.y < kTop + 200;
    g_x = Ease(Key("goal_x"), beside ? map.r() + 24 : ui.side);
    const float card = Shown(g_goal_t, GoalLife()), note = Shown(g_note_t, NoteLife());
    // the whole column at its fullest, also while it waits to come in, so that it does not meet text as it grows
    const bool card_on = g_goal_t > -50 && ui.t - g_goal_t <= GoalLife(), note_on = g_note_t > -50 && ui.t - g_note_t <= NoteLife();
    const float card_h = card_on ? 98 + Para(kBody, 0, 0, kW - 56 - 26, 0, g_h.text, kTextLines, false) + 20 : g_h.mode == 2 && g_h.title[0] ? 46 : 0;
    const float note_h = note_on ? Para(kBody, 0, 0, kW - 60 - 24, 0, g_note.c_str(), 8, false) + 30 + 12 : 0;
    const R spot{g_x - 24, kTop, kW + 24, card_h + note_h};
    const Place p = Clear(Key("clear goal"), &spot);
    if (p.held) {               // waiting for the text: it shows its whole time once the text is gone
        if (card_on) g_goal_t = ui.t;
        if (note_on) g_note_t = ui.t;
    }
    if (p.show > 0) Stands(spot);
    ui.a *= p.show;
    float h = card > 0 ? Card(kTop, card) : 0;
    if (g_h.mode == 2 && g_h.title[0] && card < 1) h = std::max(h, Line1(kTop, 1 - card));     // the card turns back into the line
    if (note > 0) Note(kTop + h + (h > 0 ? 12 : 0), note);
    ui.a = keep;
}

}  // namespace pcui
