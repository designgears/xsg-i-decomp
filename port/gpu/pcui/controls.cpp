/* The native PC UI: the Controls page's bindings (port/docs/STAGE10_INPUT.md).  A row shows two keys and a controller
 * button; its own menu has the rest: more of them, combinations, a mode, its defaults.  A new binding is what was held
 * when the first of it was let go, so two keys pressed together make a combination.  The control profiles keep every
 * binding and the controller's and mouse's settings by name: the one in use is in the usual sections, the others in
 * [control_profiles]. */
#include "controls.h"

#include "app.h"
#include "pcui.h"
#include "../menu/cfg.h"
#include "../ui/prompts.h"
#include "../xsg_input.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace pcui {
namespace {

#ifdef XSG_GPU_SDL
constexpr double kAskTime = 6;
struct {
    int kind = 0;               // 1: keys, 2: controller buttons
    uint32_t target = 0;
    Cell old;                   // what the cell had (set: something)
    bool second = false;
    double t = 0;
    std::string name;
    std::vector<int> got;       // held so far
    bool fresh = false;
    uint32_t skip = 0;          // buttons held as the question came (the press that opened it): not an answer until let go
} g_ask;

bool Fight(uint32_t t) { return t & xsginput::kFight; }
bool Moded(uint32_t t) { return t && t <= 0xffff && !(t & (t - 1)); }   // one of the game's buttons: it can have a mode
const uint32_t kCircle = 0x0020;

std::string Label(const Cell& c) { return xsginput::SrcLabel(c.pad, c.codes); }

/* The other things it does now, by their rows' names */
std::string Doing(const std::vector<uint32_t>& v) {
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) {
        const std::string q = "\"" + std::string(BindName(v[i])) + "\"";
        s = i == 0 ? q : i + 1 == v.size() ? TS("%s and %s", s.c_str(), q.c_str()) : TS("%s, %s", s.c_str(), q.c_str());
    }
    return s;
}

/* The new binding: alone, in place of the cell's old one; swapped with what it did; or doing both */
void Put(const Cell& now, int how) {
    const uint32_t t = g_ask.target;
    std::vector<uint32_t> was = xsginput::Targets(now.pad, now.codes, Fight(t));
    was.erase(std::remove(was.begin(), was.end(), t), was.end());
    if (g_ask.old.set) xsginput::Unbind(g_ask.old.pad, g_ask.old.codes, t);
    xsginput::Bind(now.pad, now.codes, t, how == 1, g_ask.second);
    if (how == 1 && g_ask.old.set)
        for (const uint32_t o : was) xsginput::Bind(g_ask.old.pad, g_ask.old.codes, o, false, false);
    xsginput::SaveBinds();
    if (how == 1 && !was.empty())
        Toast((g_ask.old.set ? TS("%s is on %s now.", Doing(was).c_str(), Label(g_ask.old).c_str()) : TS("%s no longer does %s.", Label(now).c_str(), Doing(was).c_str())).c_str(), false, false);
}

void Got(std::vector<int> codes) {
    std::sort(codes.begin(), codes.end());
    Cell now;
    now.pad = g_ask.kind == 2, now.set = true, now.codes = codes;
    g_ask.kind = 0;
    Sfx(PM_SFX_OK);
    if (g_ask.old.set && g_ask.old.pad == now.pad && g_ask.old.codes == now.codes) return;
    std::vector<uint32_t> was = xsginput::Targets(now.pad, now.codes, Fight(g_ask.target));
    was.erase(std::remove(was.begin(), was.end(), g_ask.target), was.end());
    if (was.empty()) { Put(now, 0); return; }
    AskChoice(TS("%s already does %s", Label(now).c_str(), Doing(was).c_str()), {_("Swap"), _("Keep both"), _("Cancel")}, [now](int k) {
        if (k < 2) Put(now, k == 0 ? 1 : 2);
    });
}

int KeyCount(uint32_t t) { return int(xsginput::Sources(t, false).size()); }
bool KeepsConfirm(uint32_t t, bool pad) {
    if (t != kCircle || pad || KeyCount(t) > 1) return true;
    Toast(_("Something has to confirm. Choose another key instead."), true);
    return false;
}

/* The mode's choices: normal, toggle, turbo at three speeds (presses a second) */
const struct { const char* name; int mode; } kModes[] = {
    {N_("Normal"), 0}, {N_("Toggle"), 1}, {N_("Turbo, slow"), 5}, {N_("Turbo"), 10}, {N_("Turbo, fast"), 15},
};
std::string ModeName(uint32_t t) {
    if (t == (xsginput::kAct | xsginput::kFastForward)) return xsgcfg::GetBool("game.turbo_toggle") ? _("Toggle") : _("Hold");
    const int m = xsginput::Mode(t);
    for (auto& k : kModes)
        if (k.mode == m) return _(k.name);
    char b[96];
    TF(b, sizeof b, "Turbo, %d a second", m);
    return b;
}
void ModeMenu(uint32_t t, const std::string& name) {
    if (t == (xsginput::kAct | xsginput::kFastForward)) {   // fast-forward's own: while held, or on and off
        AskChoice(TS("%s: mode", name.c_str()), {_("Hold"), _("Toggle")}, [](int k) { xsgcfg::Set("game.turbo_toggle", k ? "1" : "0"); },
                  xsgcfg::GetBool("game.turbo_toggle"));
        return;
    }
    std::vector<std::string> v;
    int at = 0;
    for (auto& k : kModes) {
        if (k.mode == xsginput::Mode(t)) at = int(v.size());
        v.push_back(_(k.name));
    }
    AskChoice(TS("%s: mode", name.c_str()), v, [t](int k) { xsginput::SetMode(t, kModes[k].mode); }, at);
}
#endif

std::string Lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

/* ------------------------------------------------------------- control profiles */
const char* const kProfileKeys[] = {   // the settings each profile has of its own
    "gamepad.confirm", "gamepad.deadzone", "gamepad.deadzone_right", "gamepad.sensitivity_left", "gamepad.sensitivity_right",
    "gamepad.invert_lx", "gamepad.invert_ly", "gamepad.invert_rx", "gamepad.invert_ry", "gamepad.swap_sticks",
    "gamepad.trigger_threshold", "gamepad.trigger_threshold_right", "mouse.turn_speed", "game.camera_mouse", "game.camera_speed",
    "game.camera_invert", "game.camera_invert_x", "game.camera_center_button", "game.turbo_toggle", "game.turbo_button",
    "game.log_button", "game.heal_button", "display.map_button", "display.photo_button", "display.photo_key",
};
const char* const kProfileSecs[] = {"keyboard", "keyboard_agws", "keyboard_actions", "gamepad", "gamepad_actions", "modes"};
constexpr char kStash[] = "control_profiles";
constexpr size_t kNameMax = 24;

bool TableKey(const char* sec, const std::string& k) { return xsgcfg::Find((std::string(sec) + "." + Lower(k)).c_str()) != nullptr; }

/* The profiles put away: id -> name */
std::map<int, std::string> Stashed() {
    std::map<int, std::string> v;
    for (auto& [k, val] : xsgcfg::Raw(kStash)) {
        const size_t dot = k.find('.');
        if (dot != std::string::npos && k.compare(dot + 1, std::string::npos, "name") == 0) v[std::atoi(k.c_str())] = val;
    }
    return v;
}
std::vector<std::string> Names() {   // the one in use among them, "Default" first, the rest by name
    std::vector<std::string> v{ProfileName()};
    for (auto& [id, n] : Stashed()) v.push_back(n);
    std::sort(v.begin(), v.end(), [](const std::string& a, const std::string& b) {
        return (a == "Default") != (b == "Default") ? a == "Default" : Lower(a) < Lower(b);
    });
    return v;
}
bool Taken(const std::string& n) {
    for (const std::string& o : Names())
        if (Lower(o) == Lower(n)) return true;
    return false;
}

/* The profile in use into [control_profiles], under its name */
void Stash() {
    auto& st = xsgcfg::Raw(kStash);
    int id = 1;
    for (auto& [i, n] : Stashed()) id = std::max(id, i + 1);
    const std::string p = std::to_string(id) + ".";
    st[p + "name"] = ProfileName();
    for (const char* sec : kProfileSecs)
        for (auto& [k, v] : xsgcfg::Raw(sec))
            if (std::strcmp(sec, "gamepad") || !TableKey(sec, k)) st[p + sec + "." + k] = v;
    for (const char* key : kProfileKeys)
        if (const xsgcfg::Meta* m = xsgcfg::Find(key); m && xsgcfg::Get(key) != m->def) st[p + "set." + key] = xsgcfg::Get(key);
}
/* Empties the sections in use: a profile of the defaults */
void Clear() {
    for (const char* sec : kProfileSecs) {
        auto& r = xsgcfg::Raw(sec);
        for (auto it = r.begin(); it != r.end();) it = !std::strcmp(sec, "gamepad") && TableKey(sec, it->first) ? std::next(it) : r.erase(it);
    }
    for (const char* key : kProfileKeys)
        if (const xsgcfg::Meta* m = xsgcfg::Find(key)) xsgcfg::Set(key, m->def);
}
/* A profile put away into the sections in use (they are empty), and out of [control_profiles] */
void Unstash(int id) {
    auto& st = xsgcfg::Raw(kStash);
    const std::string p = std::to_string(id) + ".";
    for (auto it = st.begin(); it != st.end();) {
        if (it->first.compare(0, p.size(), p)) { ++it; continue; }
        const std::string k = it->first.substr(p.size());
        const size_t dot = k.find('.');
        if (k == "name") xsgcfg::Set("gamepad.profile", it->second);
        else if (dot != std::string::npos && k.compare(0, dot, "set") == 0) xsgcfg::Set(k.substr(dot + 1).c_str(), it->second);
        else if (dot != std::string::npos) xsgcfg::Raw(k.substr(0, dot).c_str())[k.substr(dot + 1)] = it->second;
        it = st.erase(it);
    }
}
void Applied(const std::string& say) {
    xsgcfg::RawChanged();
#ifdef XSG_GPU_SDL
    xsginput::Reload();
#endif
    Toast(say.c_str(), false, false);
}
void SwitchTo(const std::string& name) {
    if (Lower(name) == Lower(ProfileName())) return;
    for (auto& [id, n] : Stashed())
        if (n == name) {
            Stash();
            Clear();
            Unstash(id);
            Applied(TS("Controls: %s", name.c_str()));
            return;
        }
}
/* A name for a profile: ok, or why not */
const char* Bad(const std::string& n) {
    if (n.empty()) return _("A profile needs a name.");
    if (n.size() > kNameMax) return _("That name is too long.");
    if (Taken(n)) return _("A profile has that name already.");
    return nullptr;
}
void Named(const char* title, const char* verb, std::function<void(const std::string&)> fn) {
    AskField(title, "", verb, false, int(kNameMax), [fn](const std::string& raw) {
        std::string n = raw;
        n.erase(0, n.find_first_not_of(' '));
        n.erase(n.find_last_not_of(' ') + 1);
        if (const char* why = Bad(n)) { Toast(why, true); return; }
        fn(n);
    });
}

}  // namespace

/* ------------------------------------------------------------- the rows' cells */
#ifdef XSG_GPU_SDL
Cells CellsOf(uint32_t t) {
    Cells r;
    const auto keys = xsginput::Sources(t, false);
    for (size_t i = 0; i < 2 && i < keys.size(); ++i) r.cell[i].set = true, r.cell[i].codes = keys[i];
    r.cell[2].pad = true;
    if (Fight(t)) {   // the controller's part in the A.G.W.S. Battle goes by the pad's buttons (xsg_input.h FightPad)
        if (const int b = xsginput::PadButtonFor(t); b >= 0) r.cell[2].set = true, r.cell[2].codes = {b};
    } else {
        auto pad = xsginput::Sources(t, true);
        std::stable_partition(pad.begin(), pad.end(), [](const auto& c) { return c.size() > 1 || xsginput::PadHas(c[0]); });   // shown: one this pad has
        if (!pad.empty()) r.cell[2].set = true, r.cell[2].codes = pad[0];
        r.more = std::max(0, int(pad.size()) - 1);
    }
    r.more += std::max(0, int(keys.size()) - 2);
    return r;
}

float DrawCell(const Cell& c, float cx, float cy, float h, float maxw, ImU32 col, bool draw) {
    if (!c.set) return 0;
    const int was = xsgui::PromptFamily();   // the pad's own pictures, whatever is in use now
    if (c.pad && was == 3) xsgui::PromptForce(xsginput::Layout());
    const auto all = [&](float x, float k, bool d) {
        float w = 0;
        for (size_t i = 0; i < c.codes.size(); ++i) {
            if (i) {
                if (d) Text(kLabel, x + w + k * 0.22f, cy, c::kText3, "+", kC);
                w += k * 0.44f;
            }
            float one = 0;
            if (c.pad) {
                const int p = xsginput::PromptOfPadButton(c.codes[i]);
                one = p >= 0 ? PadButton(p, x + w, cy, k, d) : 0;
                if (one <= 0) one = KeyCap(xsginput::PadLabel(c.codes[i], was == 3 ? -1 : was).c_str(), x + w, cy, k, col, d);   // "Options": a word on the pad too
            } else one = KeyCap(xsginput::KeyLabel(c.codes[i]).c_str(), x + w, cy, k, col, d);
            w += one;
        }
        return w;
    };
    float k = h, w = all(0, k, false);
    if (w > maxw) k = std::max(h * 0.7f, h * maxw / w), w = all(0, k, false);   // a long name (Backspace) on a smaller key
    if (w <= maxw) {
        if (draw) all(cx - w * 0.5f, k, true);
    } else {
        w = std::min(maxw, TextW(kLabel, Label(c).c_str()));
        if (draw) Text(kLabel, cx, cy, col, Label(c).c_str(), kC, maxw);
    }
    if (c.pad && was == 3) xsgui::PromptForce(-1);
    return w;
}

void BindStart(uint32_t t, const char* name, int cell) {
    if (cell == 2 && Fight(t)) {
        Toast(_("On a controller this follows the bindings of L1, R1, L2, R2, Confirm, Cancel and Menu."), false, false);
        return;
    }
    const Cells cs = CellsOf(t);
    g_ask.kind = cell < 2 ? 1 : 2;
    g_ask.target = t;
    g_ask.old = cell < 3 ? cs.cell[cell] : Cell{};
    g_ask.second = cell == 1;
    g_ask.t = ui.t;
    g_ask.name = name;
    g_ask.got.clear();
    g_ask.fresh = true;
    Sfx(PM_SFX_OK);
}
void BindClear(uint32_t t, int cell) {
    const Cells cs = CellsOf(t);
    const Cell& c = cs.cell[cell];
    if (!c.set || (cell == 2 && Fight(t)) || !KeepsConfirm(t, c.pad)) return;
    xsginput::Unbind(c.pad, c.codes, t);
    xsginput::SaveBinds();
    Sfx(PM_SFX_BACK);
}

void BindMenu(uint32_t t, const char* name_) {
    const std::string name = name_;
    struct Item { std::string text; std::function<void()> fn; bool dim = false; };
    std::vector<Item> items;
    items.push_back({_("Add a key or key combination"), [t, name] { BindStart(t, name.c_str(), 3); g_ask.kind = 1; }});
    if (!Fight(t)) items.push_back({_("Add a controller button or combination"), [t, name] { BindStart(t, name.c_str(), 3); g_ask.kind = 2; }});
    for (const bool pad : {false, true}) {
        if (pad && Fight(t)) break;
        for (const auto& codes : xsginput::Sources(t, pad))
            items.push_back({TS("Remove %s", xsginput::SrcLabel(pad, codes).c_str()), [t, pad, codes] {
                                 if (!KeepsConfirm(t, pad)) return;
                                 xsginput::Unbind(pad, codes, t);
                                 xsginput::SaveBinds();
                             }});
    }
    if (Moded(t) || t == (xsginput::kAct | xsginput::kFastForward))
        items.push_back({TS("Mode: %s", ModeName(t).c_str()), [t, name] { ModeMenu(t, name); }});
    items.push_back({_("Back to default"), [t] { xsginput::ResetOne(t); }, xsginput::IsDefault(t)});
    std::vector<std::string> names;
    uint32_t dim = 0;
    for (size_t i = 0; i < items.size() && i < 32; ++i) {
        names.push_back(items[i].text);
        if (items[i].dim) dim |= 1u << i;
    }
    AskChoice(name, names, [items](int k) { items[size_t(k)].fn(); }, 0, dim);
}

void BindDraw() {
    if (!g_ask.kind) return;
    const double left = kAskTime - (ui.t - g_ask.t);
    if (left <= 0) { g_ask.kind = 0; Sfx(PM_SFX_BACK); return; }
    Fill({0, 0, ui.W, ui.H}, IM_COL32(3, 6, 12, 150));
    const std::string title = g_ask.kind == 1 ? TS("Press a key for \"%s\"", g_ask.name.c_str()) : TS("Press a button for \"%s\"", g_ask.name.c_str());
    const float w = std::max(TextW(kHead, title.c_str()) + 96, 640.0f);
    const R r{(ui.W - w) * 0.5f, (ui.H - 236) * 0.5f, w, 236};
    Fill(r, IM_COL32(17, 25, 42, 252), 22);
    Fill({r.x, r.y, r.w, 4}, c::kGold);
    Text(kHead, r.x + 44, r.y + 58, c::kText, title.c_str(), kL, r.w - 88);
    Text(kBody, r.x + 44, r.y + 104, c::kText2, g_ask.kind == 1 ? _("Hold several keys together for a combination.") : _("Hold several buttons together for a combination."));
    if (!g_ask.got.empty()) {
        Cell c;
        c.pad = g_ask.kind == 2, c.set = true, c.codes = g_ask.got;
        DrawCell(c, r.cx(), r.y + 146, 30, r.w - 88, c::kText);
    } else {
        char b[64];
        if (g_ask.kind == 1) TF(b, sizeof b, "Esc or a click cancels. %d", int(left) + 1);
        else TF(b, sizeof b, "A click cancels. %d", int(left) + 1);
        Text(kBody, r.x + 44, r.y + 146, c::kText3, b);
    }
    Fill({r.x + 44, r.y + 192, r.w - 88, 5}, c::kWell);
    Fill({r.x + 44, r.y + 192, (r.w - 88) * float(left / kAskTime), 5}, c::kGold);
}
void BindCancel() { g_ask.kind = 0; }
bool BindPadCancel() { return g_ask.kind == 2 && !(g_ask.kind = 0); }

void BindDetail(R& in, uint32_t t) {
    const auto line = [&](const std::string& all) {
        in.top(Para(kBody, in.x, in.y, in.w, c::kText2, all.c_str(), 4) + 10);
    };
    for (const bool pad : {false, true}) {
        if (pad && Fight(t)) break;
        std::string s;
        for (const auto& codes : xsginput::Sources(t, pad)) s += (s.empty() ? "" : xsg_lang_sep()) + xsginput::SrcLabel(pad, codes);
        line(pad ? TS("Controller: %s", s.empty() ? _("none") : s.c_str()) : TS("Keys: %s", s.empty() ? _("none") : s.c_str()));
    }
    if (Moded(t) && xsginput::Mode(t)) line(TS("Mode: %s", ModeName(t).c_str()));
    in.top(Para(kBody, in.x, in.y, in.w, c::kText3, _("More keys, combinations and the mode are in the row's own menu."), 3) + 14);
}
#else
Cells CellsOf(uint32_t) { return {}; }
float DrawCell(const Cell&, float, float, float, float, ImU32, bool) { return 0; }
void BindStart(uint32_t, const char*, int) {}
void BindClear(uint32_t, int) {}
void BindMenu(uint32_t, const char*) {}
void BindDraw() {}
void BindCancel() {}
bool BindPadCancel() { return false; }
void BindDetail(R&, uint32_t) {}
#endif

/* ------------------------------------------------------------- from the shell: the input while a binding waits */
bool BindWaiting() {
#ifdef XSG_GPU_SDL
    return g_ask.kind != 0;
#else
    return false;
#endif
}
bool BindKey(int scancode, bool down) {
#ifdef XSG_GPU_SDL
    if (!g_ask.kind) return false;
    if (g_ask.kind != 1) return true;
    if (down && scancode == SDL_SCANCODE_ESCAPE && g_ask.got.empty()) { g_ask.kind = 0; Sfx(PM_SFX_BACK); return true; }
    static const struct { SDL_Scancode sc; const char* why; } kTaken[] = {
        {SDL_SCANCODE_F1, N_("F1 opens this screen.")}, {SDL_SCANCODE_F5, N_("F5 is quick save.")},
        {SDL_SCANCODE_F9, N_("F9 is quick load.")}, {SDL_SCANCODE_F10, N_("F10 is the performance overlay.")},
    };
    for (auto& k : kTaken)
        if (k.sc == scancode) {
            if (down) Toast(_(k.why), true);
            return true;
        }
    const bool had = std::count(g_ask.got.begin(), g_ask.got.end(), scancode) > 0;
    if (down && !had) g_ask.got.push_back(scancode), g_ask.t = ui.t;
    else if (!down && had) Got(g_ask.got);   // the first let go: what was held is the binding
    return true;
#else
    (void)scancode, (void)down;
    return false;
#endif
}
bool BindPad(uint32_t held) {
#ifdef XSG_GPU_SDL
    if (!g_ask.kind) return false;
    if (g_ask.kind != 2) return true;
    if (g_ask.fresh) g_ask.skip = held, g_ask.fresh = false;
    g_ask.skip &= held;
    held &= ~g_ask.skip;
    // the triggers are bits 30 and 31 here, buttons of their own in the bindings
    const auto code = [](int i) { return i == 30 ? int(SDL_GAMEPAD_BUTTON_COUNT) : i == 31 ? int(SDL_GAMEPAD_BUTTON_COUNT) + 1 : i; };
    uint32_t got = 0;
    for (const int c : g_ask.got) got |= 1u << (c == SDL_GAMEPAD_BUTTON_COUNT ? 30 : c == SDL_GAMEPAD_BUTTON_COUNT + 1 ? 31 : c);
    if (got & ~held) { Got(g_ask.got); return true; }
    for (int i = 0; i < 32; ++i)
        if ((held & ~got) >> i & 1) g_ask.got.push_back(code(i)), g_ask.t = ui.t;
    return true;
#else
    (void)held;
    return false;
#endif
}

/* ------------------------------------------------------------- the sticks */
bool StickRow(const std::string& key) {
    for (const char* k : {"gamepad.deadzone", "gamepad.sensitivity", "gamepad.invert", "gamepad.swap", "gamepad.trigger"})
        if (!key.compare(0, std::strlen(k), k)) return true;
    return false;
}
void StickPicture(R& in) {
#ifdef XSG_GPU_SDL
    int raw[6];
    uint8_t given[4];
    if (!xsginput::StickView(raw, given)) {
        in.top(Para(kBody, in.x, in.y, in.w, c::kText3, _("Connect a controller to see its sticks here."), 3) + 14);
        return;
    }
    const float rad = std::min(in.w * 0.2f, 74.0f);
    const R area = in.top(rad * 2 + 70, 18);
    const int dz[2] = {xsgcfg::GetInt("gamepad.deadzone"), xsgcfg::GetInt("gamepad.deadzone_right")};
    for (int s = 0; s < 2; ++s) {
        const float cx = area.x + area.w * (s ? 0.75f : 0.25f), cy = area.y + rad + 4;
        Disc(cx, cy, rad, c::kWell);
        Ring(cx, cy, rad, c::kLine, 1.5f);
        Disc(cx, cy, std::min(rad * float(dz[s]) / 32767, rad), IM_COL32(255, 255, 255, 18));   // the dead zone, round the centre
        // where the stick is, and what the game gets (gold; in the middle while the stick is in its dead zone)
        Disc(cx + rad * float(raw[2 * s]) / 32767, cy + rad * float(raw[2 * s + 1]) / 32767, 6, c::kText3);
        const int gx = s ? given[0] : given[2], gy = s ? given[1] : given[3];
        Disc(cx + rad * float(gx - 128) / 128, cy + rad * float(gy - 128) / 128, 8, c::kGold);
        Text(kMicro, cx, area.y + rad * 2 + 22, c::kText3, s ? _("Right stick") : _("Left stick"), kC);
        // the trigger under it, with the line it has to pass
        const R bar{cx - rad, area.y + rad * 2 + 44, rad * 2, 8};
        Fill(bar, c::kWell);
        Fill({bar.x, bar.y, bar.w * std::clamp(float(raw[4 + s]) / 32767, 0.0f, 1.0f), bar.h}, raw[4 + s] > xsgcfg::GetInt(s ? "gamepad.trigger_threshold_right" : "gamepad.trigger_threshold") ? c::kGold : c::kText3);
        const float tx = bar.x + bar.w * float(xsgcfg::GetInt(s ? "gamepad.trigger_threshold_right" : "gamepad.trigger_threshold")) / 32767;
        Line(tx, bar.y - 4, tx, bar.b() + 4, c::kText, 2);
    }
    in.top(Para(kBody, in.x, in.y, in.w, c::kText3, _("Gray: where the stick is. Gold: what the game gets. The light circle is the dead zone; under each stick its trigger."), 4) + 14);
#else
    (void)in;
#endif
}

/* ------------------------------------------------------------- profiles */
std::string ProfileName() {
    const std::string n = xsgcfg::Get("gamepad.profile");
    return n.empty() ? "Default" : n;
}
std::string ProfileShown(const std::string& n) {   // "Default" is the settings' name for it: shown in the language
    // TR: the control profile of the default bindings
    return n == "Default" ? C_("control profile", "Default") : n;
}
void ProfileMenu() {
    const std::vector<std::string> names = Names();
    std::vector<std::string> v;
    int at = 0;
    for (const std::string& n : names) {
        if (Lower(n) == Lower(ProfileName())) at = int(v.size());
        v.push_back(ProfileShown(n));
    }
    const size_t first = v.size();
    for (const char* s : {N_("New profile"), N_("Copy this profile"), N_("Rename this profile"), N_("Delete this profile")}) v.push_back(_(s));
    const uint32_t dim = names.size() < 2 ? 1u << (first + 3) : 0;
    AskChoice(_("Control profile"), v, [names, first](int k) {
        if (size_t(k) < first) { SwitchTo(names[size_t(k)]); return; }
        switch (size_t(k) - first) {
        case 0:   // from the defaults
            Named(_("New control profile"), C_("verb", "Make"), [](const std::string& n) {
                Stash();
                Clear();
                xsgcfg::Set("gamepad.profile", n);
                Applied(TS("Controls: %s, with the default bindings.", n.c_str()));
            });
            break;
        case 1:   // the one in use goes on under the new name; the old one keeps what it had
            Named(_("Copy of this control profile"), C_("verb", "Copy"), [](const std::string& n) {
                Stash();
                xsgcfg::Set("gamepad.profile", n);
                Applied(TS("Controls: %s", n.c_str()));
            });
            break;
        case 2:
            Named(_("Rename this control profile"), C_("verb", "Rename"), [](const std::string& n) {
                xsgcfg::Set("gamepad.profile", n);
                Applied(TS("Controls: %s", n.c_str()));
            });
            break;
        default:
            AskYes(TS("Delete \"%s\"?", ProfileName().c_str()), _("Its bindings and settings will be lost."), _("Delete"), [] {
                const auto st = Stashed();
                if (st.empty()) return;
                const auto to = std::find_if(st.begin(), st.end(), [](auto& e) { return e.second == "Default"; });
                Clear();
                Unstash(to != st.end() ? to->first : st.begin()->first);
                Applied(TS("Controls: %s", ProfileName().c_str()));
            }, true);
            break;
        }
    }, at, dim);
}
void NextProfile() {
    const std::vector<std::string> v = Names();
    if (v.size() < 2) { Toast(_("There is one control profile. Make more in Settings, Controls."), false, false); return; }
    for (size_t i = 0; i < v.size(); ++i)
        if (Lower(v[i]) == Lower(ProfileName())) { SwitchTo(v[(i + 1) % v.size()]); return; }
}

void MinimapSwitch() {
    const bool on = !xsgcfg::GetBool("display.minimap");
    xsgcfg::Set("display.minimap", on ? "1" : "0");
    Toast(on ? _("Minimap on.") : _("Minimap off."), false, false);
}

/* ------------------------------------------------------------- the controller that plays */
std::string DeviceName() {
    const std::string d = xsgcfg::Get("gamepad.device");
    if (d == "all" || d.empty()) return _("All");
    if (d == "last") return _("The last one used");
#ifdef XSG_GPU_SDL
    for (auto& [guid, name] : xsginput::PadList())
        if (guid == d) return name;
#endif
    return _("Not connected");
}
void DeviceMenu() {
    std::vector<std::string> v = {_("All"), _("The last one used")}, ids = {"all", "last"};
#ifdef XSG_GPU_SDL
    for (auto& [guid, name] : xsginput::PadList())
        if (std::find(ids.begin(), ids.end(), guid) == ids.end()) v.push_back(name), ids.push_back(guid);
#endif
    const std::string d = xsgcfg::Get("gamepad.device");
    int at = 0;
    for (size_t i = 0; i < ids.size(); ++i)
        if (ids[i] == d) at = int(i);
    AskChoice(_("Controller"), v, [ids](int k) {
        xsgcfg::Set("gamepad.device", ids[size_t(k)]);
#ifdef XSG_GPU_SDL
        xsginput::SettingsChanged();
#endif
    }, at);
}

}  // namespace pcui
