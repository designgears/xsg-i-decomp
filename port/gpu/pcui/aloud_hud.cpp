/* Reading aloud outside the menus (aloud.h): in a fight whose turn it is, what each button does now, the target and its HP, the
 * results; in the field an item found, a choice in a dialogue and, with [audio] read_talk, what people say without a voice.  The
 * HUD's menus and lists have the focus slab and are read by it; this says what changes in the game's own state, once each time. */
#include "aloud.h"

#include "../ui/hud.h"
#include "pm.h"
#include "xsg_lang.h"

#include "../menu/cfg.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace pcui {
namespace {
using xsgui::hud;

std::string Name(const HudUnit& u, int foes) {
    return u.enemy && foes > 1 ? TS("%s %d", u.name, u.id) : std::string(u.name);   // TR: an enemy of several of a kind: "Cerberus 2"
}
std::string Health(const HudUnit& u) {
    if (u.hp < 0) return _("HP not known");
    // TR: read aloud: a fighter's HP, "120 of 300 HP"
    return TS("%s of %s HP", Group(u.hp).c_str(), Group(u.hp_max).c_str());
}

void Fight(const HudBattle& b) {
    static int battle = -1, turn = -1, aim = -1, menu = -1, list = -1;
    static bool begun;         // "A fight begins." was said: with the first turn, by when every enemy is set up
    static std::string moves;  // the buttons' line last said
    static std::map<int, std::pair<int, int>> seen;   // each unit's HP and whether it was down, by its key
    if (b.battle != battle) battle = b.battle, turn = aim = menu = list = -1, moves.clear(), seen.clear(), begun = false;
    int foes = 0;
    for (const HudUnit& u : b.enemy) foes += u.key != 0;
    const auto unit = [&](int key) -> const HudUnit* {
        for (const HudUnit& u : b.party) if (u.key && u.key == key) return &u;
        for (const HudUnit& u : b.enemy) if (u.key && u.key == key) return &u;
        return nullptr;
    };
    const int now = b.nturn > 0 ? b.turn[0].key : 0;
    const std::string start = begun || !unit(now) ? "" : _("A fight begins.");   // read aloud before the first turn
    if (!start.empty() && ((b.moves >= 0 && now != turn) || unit(now)->enemy)) begun = true;
    if (now && now != turn && b.moves >= 0) {   // a party member's turn begins: who, how they stand, what each button does
        turn = now, moves.clear();
        if (const HudUnit* u = unit(now)) {
            std::string s = AloudJoin({start, TS("%s's turn.", u->name)});   // TR: read aloud in a fight
            s += " " + Health(*u) + ", " + TS("%d of %d EP", u->ep, u->ep_max) + ", " + TS("%d AP", u->ap) + ".";
            if (u->boost > 0) s += " " + TNS(u->boost, "%d boost.", "%d boosts.", u->boost);
            std::string them;
            for (const HudUnit& e : b.enemy)
                if (e.key && !e.dead) them += (them.empty() ? "" : "; ") + Name(e, foes) + ", " + Health(e);
            if (!them.empty()) s += " " + TS("Enemies: %s.", them.c_str());
            AloudNow(s);
        }
    } else if (const HudUnit* u = unit(now); u && u->enemy && now != turn) {   // (a party member's waits for its buttons, above)
        turn = now;
        AloudNow(AloudJoin({start, TS("%s acts.", Name(*u, foes).c_str())}));   // TR: an enemy's turn
    }
    // what a blow did, to whom: the HP after it, and who went down
    std::vector<std::string> hit;
    for (const HudUnit* side : {b.party, b.enemy})
        for (int i = 0; i < (side == b.party ? HUD_PARTY : HUD_ENEMIES); ++i) {
            const HudUnit& u = side[i];
            if (!u.key) continue;
            const auto was = seen.find(u.key);
            if (was != seen.end() && u.dead && !was->second.second) hit.push_back(TS("%s is down", Name(u, foes).c_str()));   // TR: read aloud in a fight
            else if (was != seen.end() && u.hp != was->second.first && !u.dead) hit.push_back(Name(u, foes) + ", " + Health(u));
            seen[u.key] = {u.hp, u.dead};
        }
    if (!hit.empty()) {
        std::string s;
        for (const std::string& h : hit) s += (s.empty() ? "" : ". ") + h;
        AloudNow(s + ".");
    }
    if (b.moves >= 0 && !b.menu && !b.list) {   // what the buttons do now, and what they cost: again after each blow
        static const int kOrder[4] = {PM_GLYPH_SQUARE, PM_GLYPH_TRIANGLE, PM_GLYPH_CIRCLE, PM_GLYPH_CROSS};
        std::string s;
        for (int g : kOrder)
            for (int k = 0; k < b.moves && k < HUD_MOVES; ++k) {
                const HudMove& m = b.move[k];
                if (m.glyph != g) continue;
                std::string one = PromptWord(g) + ": " + m.name;
                if (m.ap > 0) one += ", " + TS("%d AP", m.ap);
                if (m.ep > 0) one += ", " + TS("%d EP", m.ep);
                if (!m.can) one += ", " + std::string(_("unavailable"));
                else if (m.out_of_reach) one += ", " + std::string(_("out of reach"));
                s += (s.empty() ? "" : ". ") + one;
            }
        if (!s.empty() && s != moves) AloudNow(s + ".");
        moves = s;
    } else if (b.moves < 0) {
        moves.clear();
    }
    if (b.aim != aim) {
        aim = b.aim;
        if (const HudUnit* u = unit(b.aim))   // TR: read aloud: the unit the target cursor is on
            AloudNow(TS("Target: %s, %s", Name(*u, foes).c_str(), Health(*u).c_str()) + (b.aim_can ? "" : ", " + std::string(_("out of reach"))));
    }
    if (b.menu != menu) {
        menu = b.menu;
        if (b.menu) AloudPage(_("Battle menu"));
    }
    if (b.menu) AloudList(b.menu_sel, 5, {0, 0, ui.W, ui.H});
    if (b.list != list) {
        list = b.list;
        if (b.list) AloudPage(b.list == 1 ? _("Ether") : _("Items"));
    }
    if (b.list && b.list_sel >= 0 && b.list_sel < b.list_n) {
        AloudList(b.list_sel, b.list_n, {0, 0, ui.W, ui.H});
        if (b.list_why[0]) AloudWhy(b.list_why);
        AloudHelp(b.help);
    }
    if (b.menu && b.menu_sel >= 0 && b.menu_sel < 5 && b.menu_why[b.menu_sel][0]) AloudWhy(b.menu_why[b.menu_sel]);
}

void Message(const HudMessage& m) {
    if (m.kind == 2 && !m.wait) return;   // pages: once they are typed out
    std::string s = m.title;
    if (m.note[0]) s += std::string(s.empty() ? "" : ", ") + m.note;
    s = AloudJoin({s, m.text, m.kind == 3 ? TS("%s of %s HP", Group(m.hp).c_str(), Group(m.hp_max).c_str()) : ""});
    // a tutorial's heading and its first page can come under one number: each is said, once
    static std::string said;
    const std::string key = std::to_string(m.page) + "\n" + s;
    if (key == said) return;
    said = key;
    if (m.kind == 2) s = AloudJoin({s, TS("%s to go on.", PromptWord(PM_GLYPH_CIRCLE).c_str())});   // TR: read aloud after a page that waits for a button
    AloudNow(s);
}

void Result(const HudResult& r) {
    static int shown = -1;
    if (r.shown == shown || r.counting) return;   // once the figures stand
    shown = r.shown;
    std::string s = r.escaped ? _("Escaped.") : _("Victory.");
    for (const HudGain& g : r.gain) {
        if (!g.id) continue;
        s += " " + TS("%s: %s EXP", g.name, Group(g.exp_gain).c_str());   // TR: read aloud after a fight
        if (g.level_up) s += ", " + TS("level %d", g.level);
        s += ".";
    }
    if (r.money_gain) s += " " + TS("%s G.", Group(r.money_gain).c_str());
    for (int i = 0; i < r.nitem && i < 8; ++i) s += " " + std::string(r.item[i].name) + (r.item[i].n > 1 ? TS(" x%d", r.item[i].n) : "") + ".";
    AloudNow(s);
}

void Talk(const HudText& t) {
    static std::string said;
    // each window's lines as last read, and what of them was new: a page that scrolls on by a line says only that line
    static std::vector<std::string> shown[HUD_WINS];
    static std::string fresh[HUD_WINS];
    std::string all;
    for (int k = 0; k < HUD_WINS; ++k) {
        const HudWin& w = t.win[k];
        if (w.kind == HUD_WIN_NONE) shown[k].clear();
        // what scenes say has a voice of its own (a caption); an item found and a notice without a speaker ("Virtual
        // Tutorial", which waits for a button) are always read; what people say with [audio] read_talk, else only who it is
        if (!w.wait || w.kind == HUD_WIN_CAPTION) continue;
        std::string s;
        if (w.kind == HUD_WIN_TALK && w.name[0] && !xsgcfg::GetBool("audio.read_talk")) {
            s = TS("%s speaks.", w.name);    // TR: read aloud when a person's line is on screen and only voiced lines are read
        } else {
            std::vector<std::string> lines;
            for (int i = 0; i < w.n && i < 3; ++i) lines.emplace_back(w.line[i]);
            if (!lines.empty() && lines != shown[k]) {
                size_t kept = std::min(lines.size() - 1, shown[k].size());   // the most lines at its top that were the last ones' bottom
                while (kept > 0 && !std::equal(lines.begin(), lines.begin() + long(kept), shown[k].end() - long(kept))) --kept;
                shown[k] = lines;
                fresh[k] = w.name[0] && !kept ? std::string(w.name) + ": " : "";
                for (size_t i = kept; i < lines.size(); ++i) fresh[k] += std::string(i > kept ? " " : "") + lines[i];
            }
            s = fresh[k];
            if (w.kind == HUD_WIN_TALK && !w.name[0]) s = AloudJoin({s, TS("%s to go on.", PromptWord(PM_GLYPH_CIRCLE).c_str())});
        }
        all += (all.empty() ? "" : " ") + s;
    }
    static int choice = -1;
    if (t.choice.on && t.choice.n > 0) {
        if (t.choice.id != choice) {
            choice = t.choice.id;
            std::string q;
            for (int i = 0; i < t.choice.nquery && i < 3; ++i) q += std::string(i ? " " : "") + t.choice.query[i];
            AloudPage(q.empty() ? std::string(_("Choose")) : q);
        }
        AloudList(t.choice.sel, t.choice.n, {0, 0, ui.W, ui.H});
    } else {
        choice = -1;
    }
    if (all != said) {
        said = all;
        if (!all.empty()) AloudNow(all);
    }
}

}  // namespace

void AloudHud() {
    if (!AloudOn()) return;
    if (hud.battle) Fight(*hud.battle);
    if (hud.message) Message(*hud.message);
    if (hud.result) Result(*hud.result);
    if (hud.text) Talk(*hud.text);
}

}  // namespace pcui
