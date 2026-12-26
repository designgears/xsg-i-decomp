/* The native PC UI: System.  Every setting of the port that a player can use, the game's own options that still
 * mean something, the bindings, and the ways out.  It is the last page of the game's menu, and a screen of its own
 * over whatever the game is doing (pcui.cpp SystemAsk).
 *
 * The settings are rows in tables below; settings.ini holds them (menu/cfg.h), except for the game's, which are in
 * the save (pm_options.h).  The left column has the focus first when the screen opens by itself: the sections, and
 * under them quitting. */
#include "ach.h"
#include "app.h"

#include "file_dialog.h"
#include "pause.h"
#include "pcui.h"
#include "update.h"
#include "../menu/cfg.h"
#include "../menu/menu.h"
#include "../deck.h"
#include "../engine/eg_card.h"
#include "../engine/eg_hdr.h"
#include "../engine/eg_picture.h"
#include "../drawn_by.h"
#include "../monitor.h"
#include "../picture_shape.h"
#include "../ui/photo.h"
#include "../ui/prompts.h"
#include "../xsg_input.h"
#include "../audio.h"
#include "xsg_iso_check.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <vector>

namespace pcui {
namespace {

struct Opt { std::string value; const char* label; const char* help; };
struct Row {
    enum Kind { kHead, kToggle, kChoice, kSlide, kAct, kInfo, kKeys, kBind, kPath, kNumber } kind = kHead;
    std::string key;                          // the setting; rows that are not one have get and set
    const char* name = "";
    const char* help = "";
    const char* cost = "";                    // what it costs, where that is not obvious
    std::vector<Opt> opts;
    int lo = 0, hi = 0, step = 1;
    const char* fmt = "%d";
    const char* zero = nullptr;               // shown for the lowest value ("Off")
    int whole = 0;                            // kSlide: shown as a percentage of this
    uint32_t mask = 0;                        // kBind: the PS2 button
    bool advanced = false;
    std::function<const char*()> off;         // why it does nothing now, null: it works
    std::function<bool()> shown;
    std::function<std::string()> get;
    std::function<void(const std::string&)> set;
    std::function<std::vector<Opt>()> list;   // kChoice: options that come and go while the game runs (the displays)
    std::function<void()> act;                // kNumber: asks for a value (typed or chosen)
    std::function<int()> num;                 // kNumber: the value; get shows it, set sends one
    std::function<std::pair<int, int>()> span;   // kNumber: from, to

    Row& Of(int n) { whole = n; return *this; }
    Row& Cost(const char* s) { cost = s; return *this; }
    Row& Off(std::function<const char*()> f) { off = std::move(f); return *this; }
    Row& If(std::function<bool()> f) { shown = std::move(f); return *this; }
    Row& Adv() { advanced = true; return *this; }
};
struct Section {
    const char* name;
    const char* icon;
    std::vector<Row> rows;
    void (*pane)(const R&, const R&, bool&) = nullptr;   // draws it all itself
    bool more = false;                                    // its advanced rows show (its last row opens them)
};

/* ------------------------------------------------------------- state */
int g_section;
bool g_in_rows;             // the focus is on the rows; else on the left column
int g_col;                  // the left column's entry
int g_sel[16];              // the row, per section
List g_list[16];
int g_cell;                 // a binding row's cell: two keys, the gamepad
std::string g_drag;         // the slider the mouse holds
int g_way = 1;              // the last step's direction: a new value comes from there
struct { int kind = 0; uint32_t mask = 0; int old = -1; double t = 0; const char* name = ""; } g_bind;   // kind 1: a key, 2: a gamepad button
constexpr double kBindTime = 6;
const Row* g_follow;        // the focus goes to this row when its section shows next (it moved, or a link leads to it)
bool g_paused;              // the pause page shows (page_pause.cpp), not the settings
double g_view_t = -10;      // when the settings came in from it
constexpr char kMore[] = "Advanced settings";   // each section's last row, while it has hidden ones
#ifdef __APPLE__   // a Mac keeps F11 to show the desktop, and its F keys are media keys without fn
constexpr const char* kFullscreenKeys = "Control + Command + F, the window's green button or Option + Return switches at any time.";
constexpr const char* kFullscreenToo = "Control + Command + F, the green button and Option + Return do the same. The Mac may keep F11 to show the desktop.";
constexpr const char* kSettingsWhy = "Opens this screen at any time, as Command + , does. Hold fn for the F keys. On a controller: View, Share or Minus.";
#else
constexpr const char* kFullscreenKeys = "F11 or Alt + Enter switches at any time.";
constexpr const char* kFullscreenToo = "Alt + Enter does the same.";
constexpr const char* kSettingsWhy = "Opens this screen at any time. On a controller: View, Share or Minus.";
#endif

bool InGame() { return S().core.screen == PM_SCREEN_CAMP || (S().core.screen == PM_SCREEN_SYSTEM && S().core.arg); }
bool Advanced() { return xsgcfg::GetBool("menu.advanced"); }

/* ------------------------------------------------------------- the rows */
Row Head(const char* name) { Row r; r.name = name; return r; }
Row Toggle(const char* key, const char* name, const char* help) {
    Row r;
    r.kind = Row::kToggle, r.key = key, r.name = name, r.help = help;
    r.opts = {{"0", "Off", ""}, {"1", "On", ""}};
    return r;
}
Row Choice(const char* key, const char* name, const char* help, std::vector<Opt> opts) {
    Row r;
    r.kind = Row::kChoice, r.key = key, r.name = name, r.help = help, r.opts = std::move(opts);
    return r;
}
Row Slide(const char* key, const char* name, const char* help, int lo, int hi, int step, const char* fmt, const char* zero = nullptr) {
    Row r;
    r.kind = Row::kSlide, r.key = key, r.name = name, r.help = help, r.lo = lo, r.hi = hi, r.step = step, r.fmt = fmt, r.zero = zero;
    return r;
}
Row Act(const char* name, const char* help, std::function<void()> fn) {
    Row r;
    r.kind = Row::kAct, r.name = name, r.help = help, r.act = std::move(fn);
    return r;
}
Row Info(const char* name, const char* help, std::function<std::string()> get) {
    Row r;
    r.kind = Row::kInfo, r.name = name, r.help = help, r.get = std::move(get);
    return r;
}
/* Keys that are always the same: their names, with tabs between them */
Row Keys(const char* name, const char* help, const char* keys) {
    Row r;
    r.kind = Row::kKeys, r.name = name, r.help = help, r.key = "";
    r.get = [keys] { return std::string(keys); };
    return r;
}
Row Bind(const char* name, const char* button, const char* help) {
    Row r;
    r.kind = Row::kBind, r.key = button, r.name = name, r.help = help, r.mask = xsginput::TargetMask(button);
    return r;
}
/* One of the game's own options (pm_options.h): in the save, so only while a game runs. */
Row GameOption(int id, const char* name, const char* help) {
    Row r;
    r.kind = Row::kChoice, r.name = name, r.help = help;
    r.opts = id == PM_OPT_SOUND ? std::vector<Opt>{{"0", "Stereo", ""}, {"1", "Mono", ""}} : std::vector<Opt>{{"0", "On", ""}, {"1", "Off", ""}};
    r.get = [id] { return std::to_string(S().options.option[id].value); };
    r.set = [id](const std::string& v) {
        Cmd k{PM_OPTIONS_SET};
        k.arg[0] = id;
        k.arg[1] = std::atoi(v.c_str());
        Send(k);
    };
    r.off = [] { return InGame() ? nullptr : "Stored in each save. Start or load a game first."; };
    return r;
}

/* The cheats (pm_cheats.h, [cheat]): before the first one of a game, a word on what it does to its saves */
void CheatWarned(std::function<void()> fn) {
    if (S().cheats.used) { fn(); return; }
    AskYes("Use cheats?", "Saves you make from now on are marked as made with cheats, and so is every game loaded from them. Achievements unlock nothing in a marked game.", "Use cheats", fn);
}
Row Cheat(int op, const char* name, const char* help) {
    Row r = Act(name, help, [op] {
        CheatWarned([op] { Send(Cmd{op}, [](const PmReply& p) { if (p.code == PM_OK && p.msg[0]) Toast(p.msg, false); }); });
    });
    r.off = [op] {
        return !InGame() ? "Start or load a game first." : S().cheats.fight && op != PM_CHEATS_HEAL ? "Not during a fight." : nullptr;
    };
    return r;
}
Row CheatToggle(const char* key, const char* name, const char* help) {
    Row r = Toggle(key, name, help);
    r.set = [k = std::string(key)](const std::string& v) {
        if (v == "1") CheatWarned([k] { xsgcfg::Set(k.c_str(), "1"); });
        else xsgcfg::Set(k.c_str(), v);
    };
    return r;
}
Row CheatChoice(const char* key, const char* name, const char* help, std::vector<Opt> opts) {
    Row r = Choice(key, name, help, std::move(opts));
    r.set = [k = std::string(key)](const std::string& v) {
        const xsgcfg::Meta* m = xsgcfg::Find(k.c_str());
        if (m && v != m->def) CheatWarned([k, v] { xsgcfg::Set(k.c_str(), v); });
        else xsgcfg::Set(k.c_str(), v);
    };
    return r;
}

std::string Plain(const std::string& t);

/* A number with arrows: they step it (held, ever faster), Confirm or a click on it types one.  The game checks
   what is typed and says why it refuses. */
Row Number(const char* name, const char* help, int step, std::function<int()> num, std::function<std::pair<int, int>()> span,
           std::function<void(int)> put, std::function<std::string(int)> show = nullptr) {
    Row r;
    r.kind = Row::kNumber, r.name = name, r.help = help, r.step = step, r.num = num, r.span = span;
    r.get = [num, show] { return show ? show(num()) : Group(num()); };
    r.set = [put](const std::string& v) { put(std::atoi(v.c_str())); };
    r.act = [name, span, put] {
        const auto [lo, hi] = span();
        AskField(name, "A number from " + Group(lo) + " to " + Group(hi) + ".", "Set", false, 16, [put](const std::string& t) {
            long long v = 0;
            bool any = false;
            for (const char ch : t)
                if (ch >= '0' && ch <= '9') v = std::min(v * 10 + (ch - '0'), 9999999999ll), any = true;
                else if (ch != ',' && ch != '.' && ch != ' ' && ch != 'G' && ch != 'g') { any = false; break; }
            if (!any) { Toast("Type a number.", true); return; }
            put(int(std::min(v, 2147483647ll)));
        });
    };
    return r;
}

/* The values a cheat edits (pm_cheats.h PM_CHEATS_SET): of the character and the item chosen in the rows above them */
int g_cheat_who, g_cheat_item;
const PmCheatsMember& CheatWho() {
    static const PmCheatsMember none = {};
    const PmCheats& c = S().cheats;
    return c.n_members ? c.member[std::clamp(g_cheat_who, 0, c.n_members - 1)] : none;
}
const PmCheatsItem& CheatItem() {
    static const PmCheatsItem none = {};
    const PmCheats& c = S().cheats;
    return c.n_items ? c.item[std::clamp(g_cheat_item, 0, c.n_items - 1)] : none;
}
const char* CheatEditOff() { return !InGame() ? "Start or load a game first." : S().cheats.fight ? "Not during a fight." : nullptr; }
void CheatSet(int what, int who, int v) {
    CheatWarned([what, who, v] {
        Cmd k{PM_CHEATS_SET};
        k.arg[0] = what, k.arg[1] = who, k.arg[2] = v;
        Send(k);
    });
}
Row CheatValue(const char* name, const char* help, int what, int step, std::function<int()> num, std::function<std::pair<int, int>()> span,
               std::function<std::string(int)> show = nullptr) {
    const bool item = what == PM_CHEATS_V_ITEM;
    Row r = Number(name, help, step, std::move(num), std::move(span), [what, item](int v) {
        CheatSet(what, item ? CheatItem().id : what == PM_CHEATS_V_MONEY ? 0 : CheatWho().id, v);
    }, std::move(show));
    r.off = [what, item] { return CheatEditOff() ? CheatEditOff() : what != PM_CHEATS_V_MONEY && !(item ? CheatItem().id : CheatWho().id) ? "Nothing to choose." : nullptr; };
    return r;
}
/* The character or the item the rows under it edit: the arrows go through them, Confirm lists or finds one */
Row CheatPick(const char* name, const char* help, int* sel, std::function<int()> count, std::function<std::string(int)> label,
              std::function<void()> ask) {
    Row r = Number(name, help, 1, [sel, count] { return std::clamp(*sel, 0, std::max(0, count() - 1)); },
                   [count] { return std::pair<int, int>(0, std::max(0, count() - 1)); }, [sel](int v) { *sel = v; }, std::move(label));
    r.act = std::move(ask);
    r.off = [count] { return CheatEditOff() ? CheatEditOff() : count() ? nullptr : "Nothing to choose."; };
    return r;
}
void CheatAskWho() {
    const PmCheats& c = S().cheats;
    std::vector<std::string> names;
    for (int i = 0; i < c.n_members; ++i) names.push_back(c.member[i].name);
    AskChoice("Character", names, [](int k) { g_cheat_who = k; }, std::clamp(g_cheat_who, 0, std::max(0, c.n_members - 1)));
}
void CheatAskItem() {
    AskField("Find an item", "A word from its name.", "Find", false, 40, [](const std::string& q) {
        const PmCheats& c = S().cheats;
        const std::string want = Plain(q);
        for (int k = 1; k <= c.n_items && !want.empty(); ++k) {     // from the one after the chosen: the next match
            const int i = (g_cheat_item + k) % c.n_items;
            if (Plain(c.item[i].name).find(want) != std::string::npos) { g_cheat_item = i; return; }
        }
        Toast("No item has that in its name.", true);
    });
}
Row CheatMember(const char* name, const char* help, int what, int step, std::function<int(const PmCheatsMember&)> of,
                std::function<std::pair<int, int>(const PmCheatsMember&)> span, std::function<std::string(int)> show = nullptr) {
    return CheatValue(name, help, what, step, [of] { return of(CheatWho()); }, [span] { return span(CheatWho()); }, std::move(show));
}

/* Whole looks: the settings each one sets.  The row shows "Custom" when they match none. */
struct Look_ { const char* value; const char* kv[12][2]; };
const Look_ kLooks[] = {
    /* First: Standard's keys are among its own.  native_scale differs from Standard's, so that choosing Standard after it says so. */
    {"deck", {{"renderer.engine", "new"}, {"renderer.resolution", "100"}, {"renderer.native_scale", "2"},
              {"display.widescreen", "auto"}, {"renderer.shadows", "0"}, {"renderer.ao", "0"}, {"renderer.textures", "original"},
              {"display.frame_rate", "original"}, {"display.crt", "off"}, {"renderer.soft_particles", "0"}, {"renderer.antialiasing", "1"}}},
    {"pc", {{"renderer.engine", "new"}, {"renderer.resolution", "auto"}, {"renderer.native_scale", "auto"}, {"display.widescreen", "auto"}, {"renderer.shadows", "0"},
            {"renderer.ao", "0"}, {"renderer.textures", "original"}, {"display.crt", "off"}, {"renderer.soft_particles", "0"},
            {"renderer.antialiasing", "1"}}},
    {"plus", {{"renderer.engine", "new"}, {"renderer.resolution", "auto"}, {"renderer.native_scale", "auto"}, {"display.widescreen", "auto"}, {"renderer.shadows", "60"},
              {"renderer.ao", "0"}, {"renderer.textures", "original"}, {"display.crt", "off"}, {"renderer.soft_particles", "0"},
              {"renderer.antialiasing", "2"}}},
    {"ultra", {{"renderer.engine", "new"}, {"renderer.resolution", "auto"}, {"renderer.native_scale", "auto"}, {"display.widescreen", "auto"}, {"renderer.shadows", "60"},
               {"renderer.ao", "50"}, {"renderer.textures", "enhanced"}, {"renderer.sky", "enhanced"}, {"display.crt", "off"}, {"renderer.soft_particles", "1"},
               {"renderer.antialiasing", "2"}}},
    /* The PS2 chip draws 4:3 and no shadows whatever widescreen and shadows say: not asked, so that the card check's fallback to it (xsg_gpu.cpp) shows as Original */
    {"ps2", {{"renderer.engine", "ps2"}, {"display.aspect", "4:3"}, {"display.crt", "off"}}},
    {"tv", {{"renderer.engine", "ps2"}, {"display.aspect", "4:3"}, {"display.crt", "consumer"}}},
};
const Opt kLookRows[] = {
    {"pc", "Standard", "The game's own look, sharp and in widescreen."},
    {"plus", "High", "Adds dynamic shadows and finer edge smoothing."},
    {"ultra", "Ultra", "For strong graphics cards: dynamic shadows, ambient occlusion, sharper textures, the enhanced sky, soft effects and finer edge smoothing."},
    {"ps2", "Original", "Exactly the image the PS2 produced, in 4:3."},
    {"tv", "Original with CRT filter", "The same, as seen on a tube television."},
    {"deck", "Steam Deck", "Light on the battery: your display's resolution, the original frame rate, no shadows, occlusion or enhanced textures."}};
std::string LookNow() {
    for (const Look_& l : kLooks) {
        bool all = true;
        for (auto& kv : l.kv) all = all && (!kv[0] || xsgcfg::Get(kv[0]) == kv[1]);
        if (all) return l.value;
    }
    return "";
}

Row PathRow(const char* key, const char* name, const char* help, FileAsk what) {
    Row r;
    r.kind = Row::kPath, r.key = key, r.name = name, r.help = help;
    const std::string k = key;
    r.act = [k, what] {
        const bool iso = k == "game.iso";
        AskFile(what, {{"Disc images (*.iso, *.chd, *.bin, *.img)", "iso;chd;bin;img"}, {"All files", "*"}}, xsgcfg::Get(k.c_str()),
                [k, iso](const std::string& path, const std::string& error) {
                    if (path.empty()) {
                        if (!error.empty()) Toast(("The file dialog could not open: " + error).c_str(), true);
                        return;
                    }
                    if (iso) {
                        XsgIsoInfo info;
                        if (const int code = xsg_iso_check(path.c_str(), &info); code != XSG_ISO_OK) {
                            char msg[4400];
                            xsg_iso_message(code, &info, path.c_str(), msg, sizeof msg);
                            Toast(msg, true);
                            return;
                        }
                    }
                    xsgcfg::Set(k.c_str(), path);
                });
    };
    return r;
}

std::vector<Section>& Sections();
void Find();
void Jump(const char* section, const char* head);

std::vector<Section> Make() {
    const auto chip = [] { return xsgdraw::Gs(); };
    const auto lines = [] { return xsgdraw::Gs() || eg::picture::Exact(); };    // a picture of the PS2's lines, enlarged to the window
    const auto crt = [] { return xsgcfg::Get("display.crt") == "off" ? "The CRT filter is off." : nullptr; };
    const auto hdr_screen = [] { return eg::hdr::ScreenOn(); };
    const auto hdr_on = [] { return eg::hdr::On() != eg::hdr::Kind::kNone ? nullptr : "HDR is off."; };
    const auto mouse = [] { return xsgcfg::GetBool("mouse.enabled") ? nullptr : "Mouse input is off."; };
    const auto sound = [] { return xsgcfg::GetBool("audio.enabled") ? nullptr : "Audio is off."; };
    const auto uncut = [] { return xsgcfg::GetBool("game.uncensored") ? nullptr : "The uncensored scene is off."; };
    const auto original_ui = [] { return !xsgcfg::ModernUi(); };
    const auto walk = [mouse] { return xsgcfg::Get("game.camera") == "free" ? "The third-person camera uses the mouse to look around." : mouse(); };
    const auto fixed = [] { return xsgcfg::Get("game.camera") == "free" ? nullptr : "Only used by the third-person camera."; };
    const auto nomap = [] { return xsgcfg::GetBool("display.minimap") ? nullptr : "The minimap is off."; };
    const auto nophoto = [] {
        return xsgdraw::Engine() ? nullptr : "Photo mode needs the PC graphics engine.";
    };
    std::vector<Section> s;

    // ---- Display
    Row shape = Choice("", "Aspect ratio", "How wide scenes are shown. They were staged for 4:3, so a wider view shows more at the sides, now and then "
                       "a character waiting for a cue.",
                       {{"auto", "Auto", "Fills your display, ultrawide included."},
                        {"wide", "16:9", "Black bars at the sides on an ultrawide display."},
                        {"4:3", "4:3", "The original framing."},
                        {"stretch", "Stretched", "The 4:3 image stretched to the edges."}});
    shape.get = [] {
        const std::string w = xsgcfg::Get("display.widescreen");
        if (w != "0" && xsgdraw::Engine()) return std::string(w == "auto" ? "auto" : "wide");
        return std::string(xsgcfg::Get("display.aspect") == "4:3" ? "4:3" : "stretch");
    };
    shape.set = [](const std::string& v) {
        const bool wide = v == "auto" || v == "wide";
        xsgcfg::Set("display.widescreen", v == "auto" ? "auto" : v == "wide" ? "1" : "0");
        if (!wide) xsgcfg::Set("display.aspect", v == "4:3" ? "4:3" : "stretch");
        else if (xsgdraw::Gs() && !eg::card::Why()) xsgcfg::Set("renderer.engine", "new");   // only it draws wider scenes
    };
    Row tv = Choice("display.crt", "CRT filter", "Makes the image look like it does on a tube television.",
                    {{"off", "Off", ""}, {"scanlines", "Scanlines", "Only the dark gaps between lines."},
                     {"consumer", "Consumer TV", "Soft, with a slot mask and a curved screen."},
                     {"trinitron", "Trinitron", "Vertical stripes, sharper."}, {"pvm", "Studio monitor", "Crisp lines and a fine grille."},
                     {"shadow", "Shadow mask", "A dot pattern with the strongest glow."}});
    tv.set = [](const std::string& v) {
        xsgcfg::Set("display.crt", v);
        for (const char* k : {"scanlines", "mask", "halation", "bloom", "curvature"})   // each filter has its own tuning
            xsgcfg::Set((std::string("display.crt_") + k).c_str(), "-1");
    };
    Row monitor = Choice("display.monitor", "Monitor", xsgmonitor::Wayland()
                             ? "The display the game opens on. On Wayland the desktop places windows, so the game goes there in fullscreen."
                             : "The display the game opens on.", {});
    monitor.list = [] {
        static std::set<std::string> names;     // (the labels point into it)
        std::vector<Opt> o = {{"last", "The one it was on", "Where it was when you closed it."}};
        for (const std::string& n : xsgmonitor::Names()) o.push_back({n, names.insert(n).first->c_str(), ""});
        return o;
    };
    monitor.If([] { return xsgmonitor::Names().size() > 1 || xsgcfg::Get("display.monitor") != "last"; });
    s.push_back({"Display", ic::kMonitor, {
        Choice("display.fullscreen", "Display mode", kFullscreenKeys,
               {{"1", "Borderless fullscreen", ""}, {"0", "Windowed", ""}}),
        monitor,
        Choice("display.window_scale", "Window size", "You can also drag the window's edges.",
               {{"1", "480p", ""}, {"2", "720p", ""}, {"3", "900p", ""}, {"4", "1080p", ""}, {"5", "1440p", ""}})
            .Off([] { return xsgcfg::GetBool("display.fullscreen") ? "Only used in windowed mode." : nullptr; }),
        Choice("game.unfocused", "When in background", "What the game does while another window is active.",
               {{"pause", "Pause", ""}, {"mute", "Keep running, muted", ""}, {"run", "Keep running", ""}}),
        shape,
        Choice("display.cutscene_shape", "Cutscene shape", "The shape of cutscenes, with black bars at the sides. Battles, the field and menus keep the "
               "aspect ratio above.",
               {{"game", "Same as the game", ""}, {"4:3", "4:3", "As the scenes were staged."}, {"16:10", "16:10", ""}, {"16:9", "16:9", ""},
                {"21:9", "21:9", ""}}).If(xsgdraw::Engine)
            .Off([] { return xsgshape::WideW() <= 512 ? "Only used when the aspect ratio is wider than 4:3." : nullptr; }),
        Choice("display.frame_rate", "Frame rate", "Draws additional frames between the game's own for smoother motion. The speed of the game does not change.",
               {{"original", "Original", "30 or 60 frames per second, as the game draws them. The least input lag."},
                {"60", "60 FPS", ""}, {"120", "120 FPS", ""}, {"144", "144 FPS", ""}, {"165", "165 FPS", ""}, {"240", "240 FPS", ""},
                {"display", "Match display", "The refresh rate of your display."},
                {"unlimited", "Unlimited", "As many as your PC can draw. Uses the most power."}}).If(xsgdraw::Engine),
        Choice("display.present", "V-Sync", "Waits for your display before showing a new picture, so that it never tears into strips when the camera "
               "moves. The game itself always runs at 60 steps per second.",
               {{"mailbox", "On, low lag", "No tearing, and always the newest picture, so the controls feel quick. The best choice for almost every display."},
                {"fifo", "On", "No tearing. Each picture waits its turn, which adds a little lag. Choose it if \"On, low lag\" stutters. "
                               "A display below 60 Hz slows the game down."},
                {"auto", "Adaptive", "Like On, but a late picture is shown at once: a moment of tearing instead of a stutter."},
                {"immediate", "Off", "The least lag, but the picture tears when the camera moves."}}),
        Toggle("display.hdr", "HDR", "Uses the brightness of your HDR display: with the PC graphics engine, lamps, spells and the sun shine brighter than white. "
               "Text and menus stay at paper white.").Off([] { return eg::hdr::Why(); }).If(hdr_screen),
        Choice("display.hdr_white", "Paper white", "How bright white is, in the picture and in the menus.",
               {{"auto", "Auto", "As bright as your desktop."}, {"100", "100 nits", ""}, {"140", "140 nits", ""}, {"200", "200 nits", ""}, {"250", "250 nits", ""},
                {"300", "300 nits", ""}, {"400", "400 nits", ""}, {"500", "500 nits", ""}}).Off(hdr_on).If(hdr_screen),
        Choice("display.hdr_peak", "Peak brightness", "How bright the brightest highlights may be.",
               {{"auto", "Auto", "What your display reports."}, {"400", "400 nits", ""}, {"600", "600 nits", ""}, {"800", "800 nits", ""}, {"1000", "1000 nits", ""},
                {"1500", "1500 nits", ""}, {"2000", "2000 nits", ""}, {"4000", "4000 nits", ""}}).Off(hdr_on).If(hdr_screen),
        Choice("display.hdr_format", "HDR signal", "How the image goes to your display.",
               {{"auto", "Auto", ""}, {"scrgb", "scRGB", "16-bit floating point, as Windows composes the desktop."}, {"hdr10", "HDR10", "10 bits, as HDR video."}})
            .Off(hdr_on).If(hdr_screen).Adv(),
        Head("Image filter"),
        tv,
        Slide("display.crt_strength", "Filter strength", "How strongly the filter is applied.", 0, 100, 5, "%d%%").Off(crt),
        Toggle("display.crt_interlace", "Blend TV lines", "Mixes each pair of lines as an old television does, so thin striped letters and fences look "
               "solid instead of flickering. Off: the sharpest lines.").Off(crt),
        Slide("display.crt_scanlines", "Scanline intensity", "How dark the gaps between lines are.", -1, 100, 1, "%d%%", "Auto").Off(crt).Adv(),
        Slide("display.crt_mask", "Mask intensity", "How visible the stripe or dot pattern is.", -1, 100, 1, "%d%%", "Auto").Off(crt).Adv(),
        Slide("display.crt_halation", "Halation", "The wide glow of light scattered in the glass.", -1, 100, 1, "%d%%", "Auto").Off(crt).Adv(),
        Slide("display.crt_bloom", "Bloom", "How far bright areas spread.", -1, 100, 1, "%d%%", "Auto").Off(crt).Adv(),
        Slide("display.crt_curvature", "Screen curvature", "How much the screen bulges.", -1, 100, 1, "%d%%", "Auto").Off(crt).Adv(),
    }});

    // ---- Graphics
    Row look = Choice("", "Graphics preset", "Sets the options below in one step.", {std::begin(kLookRows), std::end(kLookRows)});
    look.get = LookNow;
    look.set = [](const std::string& v) { ApplyLook(v.c_str()); };
    const auto next = [] { return xsgdraw::Engine(); };
    Row engine = Choice("renderer.engine", "Graphics engine", "What draws the game. You can switch while you play.",
                        {{"new", "PC", "Drawn by your graphics card at your display's resolution, in widescreen, with the options below. The best choice."},
                         {"ps2", "Original (PS2)", "Draws exactly what the console drew, 512 x 448 in 4:3, without the options below. Choose it to see "
                                                   "the game as it was, or if something looks wrong with PC."}});
    engine.set = [](const std::string& v) {
        xsgcfg::Set("renderer.engine", v);
    };
    engine.Off(eg::card::Why);
    s.push_back({"Graphics", ic::kImage, {
        look,
        Head("Quality"),
        engine,
        Choice("renderer.resolution", "Resolution", "How finely the 3D scene is drawn. Text and menus are always sharp.",
               {{"auto", "Automatic", "As fine as your graphics card has time and memory for, up to 200%."}, {"50", "50%", ""}, {"67", "67%", ""}, {"75", "75%", ""},
                {"100", "100%", "Your display's resolution."}, {"141", "141%", ""}, {"200", "200%", "The cleanest edges."},
                {"exact", "As on the PS2", "The console's lines, multiplied."}}).If(next)
            .Off([] { return eg::picture::Exact() && xsgcfg::Get("renderer.resolution") != "exact" ? "This graphics card draws the scene only at the PS2's lines." : nullptr; }),
        Choice("renderer.antialiasing", "Edge smoothing", "Smooths jagged edges at a resolution of 100% or less. Above that it isn't needed.",
               {{"0", "Off", ""}, {"1", "Fast", "Costs almost nothing."}, {"2", "Fine", "Smoother lines and steps, for a little more."}}).If(next),
        Choice("renderer.textures", "Textures", "Sharper textures are made on this PC in the background and kept. A new place shows the original until they are ready.",
               {{"original", "Original", ""}, {"enhanced", "Enhanced", ""}}).If(next),
        Choice("renderer.texture_filter", "Texture filtering", "Smooth keeps floors and walls in the distance calm.",
               {{"original", "Original", "Samples them as the PS2 does."}, {"smooth", "Smooth", ""}}).If(next),
        Toggle("renderer.texture_dump", "Write out textures", "For texture packs: each texture is written once, when it is first seen, into the folder textures_written beside mods.").If(next).Adv(),
        Slide("renderer.shadows", "Dynamic shadows", "Characters cast real shadows on floors and walls instead of the original round blobs.", 0, 100, 5,
              "%d%%", "Off").Cost("Uses some GPU power in busy scenes.").If(xsgdraw::Engine),
        Slide("renderer.ao", "Ambient occlusion", "Soft shading in corners, under furniture and at feet.", 0, 100, 5, "%d%%", "Off").If(next),
        Slide("renderer.glow", "Glow", "Lamps, screens and other bright things shine a little past their edges.", 0, 100, 5, "%d%%", "Off").If(next),
        Slide("renderer.bounce_light", "Bounce light", "Light from lit floors and walls falls softly on the characters near them.", 0, 100, 5, "%d%%", "Off").If(next),
        Toggle("renderer.soft_particles", "Soft effects", "Spell and fire effects fade out where they meet the floor, instead of ending in a straight line.")
            .Cost("With shadows and ambient occlusion off, it makes drawing slower on a weak graphics chip.").If(next),
        Choice("renderer.sky", "Sky", "Clouds, stars and the views in the distance.",
               {{"original", "Original", "The PS2's own pictures, without their gaps and seams."},
                {"enhanced", "Enhanced", "Drifting clouds and sharp stars at your resolution, in the original's colors."}}).If(xsgdraw::Engine),
        Head("Scaling").If(lines),
        Choice("display.filter", "Upscaling", "How the picture, drawn at the PS2's lines, is enlarged to your display.",
               {{"linear", "Bilinear", "Smooth."}, {"nearest", "Nearest neighbor", "Sharp pixels."}}).If(lines),
        Choice("display.scale_mode", "Integer scaling", "Scales by whole numbers only: every pixel has the same size, with bars around the image.",
               {{"fit", "Off", ""}, {"integer", "On", ""}}).If(lines).Adv(),
        Head("Original (PS2) engine").If(chip),
        Choice("renderer.ssaa", "Anti-aliasing", "Supersampling (SSAA): several samples for every pixel, for smoother edges.",
               {{"1", "Off", ""}, {"2", "SSAA 2x", ""}, {"4", "SSAA 4x", ""}, {"8", "SSAA 8x", ""}, {"16", "SSAA 16x", ""}})
            .Cost("Each step doubles the video memory the chip uses.").If(chip).Adv(),
        Toggle("renderer.ssaa_textures", "Texture supersampling", "Samples textures as finely as edges.")
            .Off([] { return xsgcfg::GetInt("renderer.ssaa") < 2 ? "Requires anti-aliasing." : nullptr; }).If(chip).Adv(),
        Toggle("renderer.hires_scanout", "High-res output", "Uses the extra samples for a higher resolution instead of smoother edges.")
            .Off([] { return xsgcfg::GetInt("renderer.ssaa") < 4 ? "Requires SSAA 4x or higher." : nullptr; }).If(chip).Adv(),
        Head("Hardware"),
        Info("Graphics card", "To use another one, set [renderer] gpu in the settings file.", xsgmenu::GpuName),
        Toggle("renderer.vulkan_overlays", "Third-party overlays", "Lets Steam, OBS, RivaTuner and similar tools hook into the game. Turn it on if one of them "
               "does not see the game.").Cost("Makes drawing a little slower.").Adv(),
    }});

    // ---- Audio
    s.push_back({"Audio", ic::kSpeakerHigh, {
        Toggle("audio.enabled", "Audio", "Turns all sound on or off."),
        Choice("audio.device", "Output device", "Where the sound plays. If it is unplugged, the system default plays until it is back.", {}).Off(sound),
        Slide("audio.master", "Master volume", "", 0, 100, 5, "%d%%", "Muted").Off(sound),
        Slide("audio.music", "Music volume", "", 0, 100, 5, "%d%%", "Muted").Off(sound),
        Slide("audio.effects", "Effects volume", "Footsteps, doors, weapons and menus.", 0, 100, 5, "%d%%", "Muted").Off(sound),
        Slide("audio.voice", "Voice volume", "Voices in cutscenes. A cutscene's music is mixed into the same recording, so it follows this volume.",
              0, 100, 5, "%d%%", "Muted").Off(sound),
        Slide("audio.movie", "Movie volume", "The sound of the movies.", 0, 100, 5, "%d%%", "Muted").Off(sound),
        GameOption(PM_OPT_SOUND, "Audio output", "Stereo, or mono for a single speaker. Stored in your save."),
        Choice("audio.latency", "Audio latency", "How far ahead the sound is prepared.",
               {{"low", "Low", "About 25 ms. Sound closest to the picture, for a fast PC."}, {"normal", "Normal", "About 50 ms."},
                {"high", "High", "About 100 ms. If the sound crackles or drops out."}}).Off(sound).Adv(),
        Toggle("audio.sound_driver", "Sound engine", "The console's own sound program, which plays all music, effects and voices. Off is for testing only: "
               "the game is silent without it.").Adv(),
    }});

    // ---- Gameplay: what most change first, the finer rows behind its Advanced settings
    s.push_back({"Gameplay", ic::kSlidersHorizontal, {
        Choice("game.difficulty", "Difficulty", "Changes the damage dealt and taken in fights, the experience, points and money they bring, and how fast "
               "the Boost gauge fills. Enemies keep their HP, so story fights go as written. You can change it at any time.",
               {{"story", "Story", "Twice the damage dealt, 40% taken, 50% more rewards, Boost twice as fast. Achievements pause."},
                {"easy", "Easy", "40% more damage dealt, 70% taken, 25% more rewards, Boost 50% faster. Achievements pause."},
                {"original", "Original", "The game's own numbers."},
                {"hard", "Hard", "80% damage dealt, 140% taken, Boost 25% slower."},
                {"expert", "Expert", "60% damage dealt, 180% taken, Boost at half speed."}}),
        Choice("game.battle_speed", "Battle speed", "Speeds up attacks, Ether and enemy turns. Menus and texts keep their pace.",
               {{"normal", "Normal", "The original speed."}, {"fast", "Fast", "Up to twice as fast."}, {"fastest", "Fastest", "Up to three times as fast."}}),
        Toggle("game.auto_battle", "Auto battle button", "In fights, L3 (the left stick's click, or its key) or a click on the button lets the party fight by "
               "itself: it heals and revives, boards an A.G.W.S. against a tough enemy, hits weaknesses it knows and otherwise "
               "attacks. Any other button takes over again."),
        Choice("game.auto_battle_items", "Auto battle items", "What the auto battle may take from the bag.",
               {{"basic", "Basic", "The ones the shops sell: Med Kits up to DX, Ether Packs up to S, Revive."},
                {"all", "All", "Any item that heals, revives or gives back EP, the smallest that does the job."}})
            .Off([] { return xsgcfg::GetBool("game.auto_battle") ? nullptr : "Auto battle button is off."; }),
        Head("Text"),
        Choice("game.text_speed", "Text speed", "How fast dialogue appears. Subtitles always appear at once.",
               {{"normal", "Normal", "The original speed."}, {"fast", "Fast", "Three times as fast."}, {"instant", "Instant", ""}}),
        Slide("display.text_size", "Text size", "The size of what people say, of the subtitles in cutscenes and movies, and of the menus' and the fights' text as far as there is room. Long lines wrap.",
              80, 150, 10, "%d%%").If([] { return xsgcfg::ModernUi(); }),
        Toggle("display.subtitle_backing", "Subtitle background", "A dark band behind subtitles, so they stay readable on bright scenes.")
            .If([] { return xsgcfg::ModernUi(); }),
        Toggle("game.text_auto", "Auto-advance text", "Turns the page after the time it takes to read it. A line in the box shows how long it stays. \xee\x80\x86 switches this during dialogue."),
        Choice("game.text_auto_speed", "Auto-advance speed", "How long a page stays, depending on how much there is to read.",
               {{"slow", "Slow", ""}, {"normal", "Normal", ""}, {"fast", "Fast", ""}})
            .Off([] { return xsgcfg::GetBool("game.text_auto") ? nullptr : "Auto-advance text is off."; }),
        Head("Camera"),
        Choice("game.camera", "Camera mode", "How you see the world while you explore. Cutscenes and battles keep their own cameras.",
               {{"fixed", "Original", "The fixed camera angles of each area."},
                {"free", "Third person", "Follows your character. Turn it with the mouse, the right stick or the arrow keys, zoom with the mouse wheel."}}),
        Slide("game.camera_distance", "Camera distance", "How far behind your character the camera stays. The mouse wheel changes it too.", 10, 80, 2, "%d%%").Of(32).Off(fixed),
        Slide("game.camera_fov", "Field of view", "Vertical, for the third-person camera.", 35, 80, 5, "%d\xc2\xb0").Off(fixed),
        Slide("game.camera_speed", "Stick sensitivity", "How fast the right stick turns the camera.", 20, 300, 10, "%d%%").Off(fixed),
        Slide("game.camera_mouse", "Mouse sensitivity", "How fast the mouse turns the camera.", 20, 300, 10, "%d%%").Off(fixed),
        Toggle("game.camera_invert", "Invert camera Y-axis", "").Off(fixed),
        Choice("game.camera_curve", "Stick response", "How the right stick's push becomes turning speed.",
               {{"linear", "Linear", "As far as you push, as fast it turns."}, {"standard", "Standard", "Slower near the middle, for small corrections."},
                {"precise", "Precise", "Slower still near the middle; full speed only at the edge."}}).Off(fixed).Adv(),
        Toggle("game.camera_follow", "Auto-rotate camera", "Swings behind your character while you run, unless you turn it yourself.").Off(fixed).Adv(),
        Choice("game.camera_center_button", "Center camera button", "Turns the camera behind your character. On the keyboard: the key bound to R3 (3).",
               {{"none", "None", ""}, {"r3", "Right stick click", "If it is photo mode's button too, photo mode opens with its key or from the pause screen."},
                {"l3", "Left stick click", "Unless the large map, the goal or fast-forward has it."}}).Off(fixed).Adv(),
        Toggle("game.camera_invert_x", "Invert camera X-axis", "").Off(fixed).Adv(),
        Head("Fast-forward"),
        Choice("game.turbo_speed", "Fast-forward speed", "How fast the game runs while you fast-forward.",
               {{"2", "2x", ""}, {"3", "3x", ""}, {"4", "4x", ""}, {"8", "8x", ""}, {"uncapped", "Unlimited", ""}}),
        Choice("game.turbo_sound", "Fast-forward sound", "What of the sound speeds up with the picture. It keeps its pitch.",
               {{"cutscenes", "Cutscenes", "Voices and the scene's sound keep up with the picture, so lines stay whole. At 8x and more only snatches are heard."},
                {"always", "Always", "Music and effects speed up too."},
                {"never", "Never", "All sound keeps its pace, so a line can be cut short."}}),
        Choice("game.turbo_toggle", "Fast-forward mode", "",
               {{"0", "Hold", "Runs while you hold it."}, {"1", "Toggle", "One press starts it, another one stops it."}}),
        Choice("game.turbo_button", "Controller button", "The button that fast-forwards. The usual buttons all have a use somewhere (the stick "
               "clicks: the large map, auto battle, the camera), so a stick click does nothing else in the game once it is chosen.",
               {{"extra", "Extra button", "A PlayStation touchpad's click, a back paddle, or an Xbox Share or Switch Capture button, where the controller has one. "
                 "Without one, fast-forward has no button."},
                {"none", "None", ""}, {"l3", "Left stick click", ""}, {"r3", "Right stick click", ""}}).Adv(),
        Head("Cutscenes"),
        Toggle("game.movies", "Movies", "The pre-rendered movies between chapters. Off skips them."),
        Toggle("game.uncensored", "Uncensored scene", "Plays movie 3039C in the uncensored version of the Japanese release, with English voices. Needs that version's file, "
               "3039C_un.pss, in the folder for uncensored files."),
        Toggle("game.uncensored_subs", "Uncensored scene subtitles", "English subtitles at the top. The Japanese ones are part of the movie.").Off(uncut),
        PathRow("game.uncensored_dir", "Uncensored files", "The folder with the uncensored movie. Default: \"uncensored\" next to the game.", FileAsk::kFolder).Off(uncut).Adv(),
        Head("Saves"),
        Toggle("game.autosave", "Autosave", "Saves when you enter a room, at most once a minute.").If([] { return xsgcfg::ModernUi(); }),
        Toggle("game.save_anywhere", "Save anywhere", "Lets you save from the menu wherever it is safe. Off: only at save points, like on the PS2.")
            .If([] { return xsgcfg::ModernUi(); }),
        Slide("game.autosave_keep", "Autosave slots", "A new autosave replaces the oldest one. Your own saves are never touched.", 1, 20, 1, "%d")
            .Off([] { return xsgcfg::GetBool("game.autosave") ? nullptr : "Autosave is off."; }).If([] { return xsgcfg::ModernUi(); }).Adv(),
        PathRow("game.save_dir", "Save folder", "Where your saves are kept. Saves already in the old folder stay there.", FileAsk::kFolder)
            .If([] { return xsgcfg::ModernUi(); }).Adv(),
        Toggle("game.memcard", "Memory card", "A memory card in slot 1 for the classic interface.").If(original_ui),
        PathRow("game.memcard_dir", "Memory card folder", "Where that card's saves are stored.", FileAsk::kFolder).If(original_ui),
        Head("Compatibility"),
        Choice("game.fps_limit", "Game speed", "How fast the game itself runs: everything except audio. For smoother motion at normal speed use Display, Frame rate.",
               {{"60", "Normal", ""}, {"30", "Half", ""}, {"120", "Double", ""}, {"uncapped", "As fast as possible", "Far too fast to play."}}).Adv(),
        Toggle("game.modified_disc", "Allow modified discs", "Accepts a copy of the disc that differs from the US release, such as a fan translation, as long as its game files keep their size.").Adv(),
    }});

    // ---- Interface: what is drawn over the game, and its helpers
    s.push_back({"Interface", ic::kListBullets, {
        Choice("display.ui", "Interface style", "Menus, dialogue, shops, saves and the battle display.",
               {{"modern", "Modern", "Sharp at any resolution, made for keyboard, mouse and controller."},
                {"original", "Classic", "The original PS2 interface. Saves go to memory cards."}}),
        Slide("display.hud_inset", "HUD position", "Moves health, turn order, minimap, goal and button prompts from the sides toward the center, so your eyes travel less on an ultrawide display. "
              "The image and the menus stay as they are.", 0, 100, 5, "%d%% in", "Screen edges").If([] { return xsgcfg::ModernUi(); }),
        Toggle("display.ui_motion", "Interface animations", "Turn this off if moving menus bother you.").If([] { return xsgcfg::ModernUi(); }),
        Choice("overlay.mode", "Performance overlay", "Shown in the corner of the screen. F10 switches it at any time.",
               {{"off", "Off", ""}, {"fps", "FPS", ""}, {"full", "Detailed", ""}}),
        Head("Hints"),
        Toggle("game.hints", "Control hints", "A short hint at the foot of the screen the first time a control is of use: moving, talking, the menu, the map, "
               "pause, the free camera and choosing a target in a fight. Each one goes for good once you have done what it says.")
            .If([] { return xsgcfg::ModernUi(); }),
        Act("Show the hints again", "Every control hint comes once more, as for a new player.", [] {
            HintsAgain();
            Toast("The control hints will show again.", false);
        }).Off([] { return xsgcfg::GetBool("game.hints") ? nullptr : "Control hints are off."; }).If([] { return xsgcfg::ModernUi(); }),
        Toggle("game.progress_hints", "Exploration hints", "Says when an area still has something to find. The Progress page lists what."),
        Head("Quick heal"),
        Choice("game.quick_heal", "Quick heal", "Press H while exploring to heal the party without opening the menu. It heals everybody under 90% HP and says what it used.",
               {{"ethers", "Ethers, then items", "Healing Ethers while there is EP, then healing items."}, {"items", "Items only", "Keeps your EP."},
                {"off", "Off", ""}}).If([] { return xsgcfg::ModernUi(); }),
        Choice("game.heal_button", "Quick heal button", "The controller button that heals the party while you explore. If fast-forward or the goal has the same button, they keep it. M still opens the map if you choose the large map's button.",
               {{"none", "None", ""}, {"l3", "Left stick click", ""}, {"r3", "Right stick click", ""}})
            .If([] { return xsgcfg::ModernUi() && xsgcfg::Get("game.quick_heal") != "off"; }),
        Head("Goal and log"),
        Choice("game.log_goal", "Goal on screen", "The story's current goal, top left, while you explore. J shows it at any time.",
               {{"change", "When it changes", "For a few seconds when it changes and after loading."}, {"always", "Always", "Small, all the time."},
                {"off", "Off", "Only when you press J."}}),
        Toggle("game.log_warnings", "Missable warnings", "Shortly before the story leaves places behind for good, says how many things there you have not found."),
        Toggle("game.log_sides", "Side goals", "The Log lists Segment Addresses, emails, errands, optional fights and minigame prizes, and a note says when one begins or ends."),
        Choice("game.log_button", "Goal button", "The controller button that shows the current goal. It then does nothing else in the game. If it is the large map's button too, it shows the goal, and M still opens the map.",
               {{"none", "None", ""}, {"l3", "Left stick click", ""}, {"r3", "Right stick click", ""}}).Adv(),
        Head("Map"),
        Toggle("display.minimap", "Minimap", "The room's map in a corner while you explore. M or the large map button opens the large map."),
        Choice("display.minimap_size", "Minimap size", "", {{"small", "Small", ""}, {"medium", "Medium", ""}, {"large", "Large", ""}}).Off(nomap),
        GameOption(PM_OPT_RADAR, "Radar", "The game's radar: people and enemies near you, on the minimap or in its own disc. Stored in your save."),
        Toggle("display.minimap_chests", "Show containers", "Chests and boxes on the maps, opened or not, and on a room's card what is still to find there. A spoiler for the explorer."),
        Choice("display.minimap_turn", "Minimap orientation", "",
               {{"camera", "With the camera", "Up is where the camera looks."}, {"north", "North up", "The room keeps its direction."}}).Off(nomap).Adv(),
        Choice("display.minimap_corner", "Minimap position", "",
               {{"top_left", "Top left", ""}, {"top_right", "Top right", ""}, {"bottom_left", "Bottom left", ""}, {"bottom_right", "Bottom right", ""}}).Off(nomap).Adv(),
        Slide("display.minimap_opacity", "Minimap opacity", "", 30, 100, 5, "%d%%").Off(nomap).Adv(),
        Toggle("display.map_doors", "Show doors", "Doors and exits on the maps. A shut one has a lock, and a clock or a hexagon when the story or a Segment Address keeps it shut.").Adv(),
        Toggle("display.map_ladders", "Show ladders and lifts", "Where a ladder or a lift takes you to another room, on the maps.").Adv(),
        Toggle("display.map_saves", "Show save points", "Save points on the maps.").Adv(),
        Toggle("display.map_shops", "Show shops", "Shops on the maps.").Adv(),
        Toggle("display.map_machines", "Show EVS points", "EVS points, where the simulator starts, and the way back out of it, on the maps.").Adv(),
        Choice("display.map_button", "Large map button", "The controller button that opens the large map. While you explore it does nothing else. If fast-forward or the goal has the same button, they keep it.",
               {{"none", "None", ""}, {"l3", "Left stick click", ""}, {"r3", "Right stick click", ""}}).Adv(),
    }});

    // ---- Controls
    s.push_back({"Controls", ic::kGameController, {
        Head("Controller"),
        Choice("gamepad.confirm", "Confirm button", "The PS2 version confirms with the right button and cancels with the bottom one.",
               {{"pc", "Bottom", "A on an Xbox controller, Cross on a PlayStation one. On Nintendo controllers it is A, on the right."},
                {"ps2", "Right", "Like on the PS2: B on an Xbox controller, Circle on a PlayStation one."}}),
        Slide("gamepad.rumble", "Vibration", "How strongly the controller vibrates.", 0, 100, 10, "%d%%", "Off"),
        Slide("gamepad.deadzone", "Stick deadzone", "Raise this if a character moves without you touching the stick.",
              0, 16000, 500, "%d%%").Of(32767),
        Slide("gamepad.trigger_threshold", "Trigger deadzone", "How far a trigger has to be pressed before it counts.", 0, 32000, 1000, "%d%%").Of(32767).Adv(),
        Choice("gamepad.layout", "Controller type", "The kind of controller you play with. It names the buttons, and on a Nintendo controller A, on the right, confirms.",
               {{"auto", "Auto-detect", ""}, {"xbox", "Xbox", ""}, {"playstation", "PlayStation", ""}, {"nintendo", "Nintendo", ""}}),
        Choice("display.prompts", "Button prompts", "Which buttons the game shows on screen.",
               {{"auto", "Auto", "Follows the device you are using."}, {"xbox", "Xbox", ""}, {"playstation", "PlayStation", ""},
                {"nintendo", "Nintendo", ""}, {"deck", "Steam Deck", ""}, {"keyboard", "Keyboard", ""}}),
        Choice("display.prompt_style", "Button icon style", "", {{"default", "Color", ""}, {"white", "White", ""}, {"outline", "Outline", ""}}).Adv(),
        Head("Mouse"),
        Toggle("mouse.enabled", "Mouse input", "Left click confirms, right click cancels, the wheel scrolls, the middle button opens the menu."),
        Choice("mouse.field", "Movement", "How you walk with the mouse.",
               {{"hold", "Hold to move", "Walks toward the cursor while the button is held, and runs when it is far."}, {"click", "Click to move", "Walks to a spot, or up to a person to talk."},
                {"off", "Off", ""}}).Off(walk),
        Toggle("mouse.hover", "Hover to select in battle", "Pointing at an entry in battle selects it and a click confirms. Off: only a click selects.").Off(mouse),
        Toggle("mouse.click_advances", "Click to advance text", "A click anywhere turns the page during dialogue.").Off(mouse),
        Slide("mouse.run_radius", "Run distance", "How far from your character the cursor has to be before they run.", 16, 400, 8, "%d").Off(mouse).Adv(),
        Slide("mouse.hide_after", "Hide cursor after", "Hides the mouse pointer when it has not moved for this long.", 0, 30, 1, "%d s", "Never"),
        Head("A.G.W.S. Battle"),
        Choice("game.agws_controls", "Control scheme", "",
               {{"pc", "Modern", "One stick or the keys move, the other stick or the mouse turns."},
                {"sticks", "Tank controls", "Like on the PS2: each stick drives one side."}}),
        Slide("mouse.turn_speed", "Mouse sensitivity", "", 20, 300, 10, "%d%%").Off(mouse),
        Head("Key bindings"),
        Bind("Confirm / Interact", "CIRCLE", "Confirms, turns the page, opens doors and chests. An attack button in battle. It confirms in these menus too."),
        Bind("Cancel / Back", "CROSS", "Goes back. In battle it opens the command menu or ends the turn. It goes back in these menus too."),
        Bind("Menu / Skip cutscene", "TRIANGLE", "Opens the menu while you explore. Hold it to skip a cutscene. An attack button in battle."),
        Bind("Shoot", "SQUARE", "Shoots at things you can destroy. An attack button in battle."),
        Bind("Walk", "R2", "Hold it to walk instead of running."),
        Bind("Previous page / Show names", "L1", "The previous page or character. In battle it shows or hides the names of the attacks."),
        Bind("Next page / Boost", "R1", "The next page or character. In battle, hold it to boost."),
        Bind("Pause", "START", "The game's own pause screen."),
        Bind("Move up", "UP", ""),
        Bind("Move down", "DOWN", ""),
        Bind("Move left", "LEFT", ""),
        Bind("Move right", "RIGHT", ""),
        Bind("Camera left", "RS_LEFT", "Turns the third-person camera, as the right stick does. The arrow keys do it too.").Adv(),
        Bind("Camera right", "RS_RIGHT", "Turns the third-person camera, as the right stick does. The arrow keys do it too.").Adv(),
        Bind("Camera up", "RS_UP", "Tilts the third-person camera, as the right stick does. The arrow keys do it too.").Adv(),
        Bind("Camera down", "RS_DOWN", "Tilts the third-person camera, as the right stick does. The arrow keys do it too.").Adv(),
        Bind("L2", "L2", "Hardly used by the game.").Adv(),
        Bind("L3", "L3", "Auto battle in fights. While you explore, the large map, unless Interface, Map gives that to another button."),
        Bind("R3", "R3", "Turns the third-person camera behind your character (Gameplay, Camera), or opens photo mode (Controls, Photo mode)."),
        Bind("Select", "SELECT", "Not used by itself.").Adv(),
        Head("Key bindings: A.G.W.S. Battle"),
        Bind("Left weapon", "WEAPON_LEFT", "Also the left mouse button.").Adv(),
        Bind("Right weapon", "WEAPON_RIGHT", "Also the right mouse button.").Adv(),
        Bind("Combined weapon", "WEAPON_BOTH", "Fires a two-handed weapon, or the combined attack some pairs of weapons have. Also the middle mouse button.").Adv(),
        Bind("Boost", "BOOST", "Tap to dash. Hold to keep boosting while the booster lasts.").Adv(),
        Bind("Jump", "JUMP", "Jumps and turns toward the opponent.").Adv(),
        Bind("Brake", "BRAKE", "Stops at once.").Adv(),
        Bind("Drop weapon", "THROW", "Hold it and press a weapon's button to throw that weapon away.").Adv(),
        Bind("Turn left", "TURN_LEFT", "For playing without a mouse.").Adv(),
        Bind("Turn right", "TURN_RIGHT", "For playing without a mouse.").Adv(),
        Head("Reset"),
        Act("Reset keyboard bindings", "Restores the default keys. In these menus Enter, Esc, the arrow keys and the mouse work whatever is bound.", [] {
            AskYes("Reset keyboard bindings?", "Your own key bindings will be lost.", "Reset", [] { xsginput::ResetBinds(true, false); });
        }),
        Act("Reset controller bindings", "Restores the default buttons. In these menus the d-pad, the left stick and View work whatever is bound.", [] {
            AskYes("Reset controller bindings?", "Your own button bindings will be lost.", "Reset", [] { xsginput::ResetBinds(false, true); });
        }),
        Head("Shortcuts"),
        Keys("Settings", kSettingsWhy, "Esc\tF1"),
        Keys("Fast-forward", "", "Tab"),
        Keys("Large map", "While you explore.", "M"),
        Keys("Quick save", "", "F5"),
        Keys("Quick load", "", "F9"),
        Keys("Performance overlay", "", "F10"),
        Keys("Fullscreen", kFullscreenToo, "F11"),
        Keys("Screenshot", "", "F12"),
        Head("Photo mode"),
        Choice("display.photo_key", "Photo mode key", "Opens photo mode, which is also on the pause screen. The game stands still while it is open.",
               {{"none", "None", ""}, {"f2", "F2", ""}, {"f3", "F3", ""}, {"f4", "F4", ""}, {"f6", "F6", ""}, {"f7", "F7", ""}, {"f8", "F8", ""},
                {"p", "P", "Unless P is one of your key bindings."}, {"home", "Home", ""}, {"insert", "Insert", ""}}).Off(nophoto),
        Choice("display.photo_button", "Photo mode button", "If the large map, the goal or fast-forward has the same button, they keep it.",
               {{"none", "None", ""}, {"r3", "Right stick click", ""}, {"l3", "Left stick click", ""}, {"l3+r3", "Both stick clicks", "Pressed together."}}).Off(nophoto),
        Toggle("display.photo_double", "Double-size pictures", "Photo mode takes its pictures at twice the size of the window. They take longer.").Off(nophoto).Adv(),
    }});

    // ---- Accessibility: each is as the game is until it is changed.  The rows from other sections are repeated here, to have them together.
    const auto modern = [] { return xsgcfg::ModernUi(); };
    const auto shakes = [] { return xsgcfg::GetInt("gamepad.rumble") > 0 ? nullptr : "Vibration is off."; };
    s.push_back({"Accessibility", ic::kEye, {
        Head("Motion and light"),
        Slide("display.screen_shake", "Screen shake", "How much the camera shakes in fights and cutscenes: when a blow lands, in earthquakes and explosions.", 0, 100, 10, "%d%%", "Off"),
        Slide("display.flashes", "Flash brightness", "How bright full-screen flashes are in fights and cutscenes. Even at the lowest setting a flash still shows, "
              "only dimmer. A fade to white between two scenes stays as it is.", 20, 100, 10, "%d%%")
            .Off([] { return xsgdraw::Engine() ? nullptr : "Needs the PC graphics engine."; }),
        Toggle("display.ui_motion", "Interface animations", "Turn this off if moving menus bother you.").If(modern),
        Head("Vibration"),
        Slide("gamepad.rumble", "Vibration", "How strongly the controller vibrates.", 0, 100, 10, "%d%%", "Off"),
        Slide("gamepad.rumble_heavy", "Heavy rumble", "The controller's strong motor: blows, falls, explosions.", 0, 100, 10, "%d%%", "Off").Off(shakes),
        Slide("gamepad.rumble_light", "Light rumble", "The controller's fine motor: a short buzz.", 0, 100, 10, "%d%%", "Off").Off(shakes),
        Head("Color and text"),
        Toggle("display.color_safe", "Color-blind-safe marks", "Marks told apart by color alone take colors that every kind of color blindness keeps apart: people and "
               "enemies on the maps, sides and states in fights, the HP a bar just lost, the kinds of moves. A ring marks enemies on the maps, a warning sign "
               "a party member low on HP.").If(modern),
        Slide("display.text_size", "Text size", "The size of what people say, of the subtitles in cutscenes and movies, and of the menus' and the fights' text as far as there is room. Long lines wrap.", 80, 150, 10, "%d%%").If(modern),
        Toggle("display.subtitle_backing", "Subtitle background", "A dark band behind subtitles, so they stay readable on bright scenes.").If(modern),
        Head("Controls"),
        Choice("game.skip", "Skip cutscenes", "How the Menu / Skip cutscene button skips a cutscene. A click on the prompt skips it too.",
               {{"hold", "Hold", "Hold the button for a second."}, {"press", "Press", "Press it while the prompt shows. The first press shows it."}}),
        Choice("game.turbo_toggle", "Fast-forward mode", "",
               {{"0", "Hold", "Runs while you hold it."}, {"1", "Toggle", "One press starts it, another one stops it."}}),
        Choice("mouse.pointer_size", "Pointer size", "", {{"system", "System", "Your system's pointer."}, {"large", "Large", "Twice the size."},
                                                         {"larger", "Extra large", "Three times the size."}}).Off(mouse),
    }});

    // ---- Cheats
    const std::vector<Opt> rates = {{"1", "Normal", "As in the game."}, {"2", "2x", ""}, {"3", "3x", ""}, {"5", "5x", ""}, {"10", "10x", ""}};
    const auto of_two = [](int v, int most) { return Group(v) + " / " + Group(most); };
    s.push_back({"Cheats", ic::kMagicWand, {
        Head("Saves"),
        Info("This game", "Once a game has used a cheat, the saves made from it carry a mark.",
             [] { return std::string(!InGame() ? "No game running" : S().cheats.used ? "Marked as played with cheats" : "No cheats used"); }),
        Head("Once"),
        Cheat(PM_CHEATS_MONEY, "Add 100,000 G", "Money stops at 999,999,999 G, as in the game."),
        Cheat(PM_CHEATS_ITEMS, "Stock up on items", "99 of every item you have and of every item sold in shops. Equipment and key items are not included."),
        Cheat(PM_CHEATS_POINTS, "Add 1,000 points", "T.Pts, E.Pts and S.Pts for every character."),
        Cheat(PM_CHEATS_LEVEL, "Level up everyone", "Every character gains one level, with the stats and Skills it brings."),
        Cheat(PM_CHEATS_HEAL, "Restore HP and EP", "Everyone, also in the middle of a fight. Fallen characters stay down in a fight."),
        Head("While on"),
        CheatToggle("cheat.one_hit", "One-hit kills", "Every enemy the party hits falls. Enemies the story keeps unbeatable stay so."),
        CheatToggle("cheat.no_encounters", "No enemy encounters", "Walking into an enemy starts no fight. Fights the story starts still happen."),
        CheatToggle("cheat.party_haste", "Party haste", "The party gets its turns about twice as often, as under Haste."),
        CheatToggle("cheat.no_damage", "No damage", "The party loses no HP, also in an A.G.W.S. Fights the story lets you lose, or in which you cannot hurt the enemy, stay as they are."),
        CheatToggle("cheat.no_ailments", "No status ailments", "Poison, Stop and the other bad states do not affect the party. Fights the story lets you lose stay as they are."),
        CheatToggle("cheat.keep_items", "Unlimited items", "Using an item, in a fight or in the menu, does not use it up. Selling one still does."),
        CheatToggle("cheat.keep_ep", "Unlimited EP", "Ethers and everything else that costs EP cost the party nothing."),
        CheatToggle("cheat.boost", "Boost always ready", "Every character can Boost at any time in a fight."),
        Head("After a fight"),
        CheatChoice("cheat.drops", "Item drops", "What the enemies leave behind.",
                    {{"off", "Normal", "As in the game."}, {"always", "Always", "Every enemy that carries an item drops one. A rare one comes as often as in the game."},
                     {"rare", "Always rare", "The rare item where an enemy has one, its usual one otherwise."}}),
        CheatChoice("cheat.exp_rate", "Experience gained", "On top of the difficulty. A character's experience stops at 9,999,999.", rates),
        CheatChoice("cheat.money_rate", "Money gained", "On top of the difficulty. Money stops at 999,999,999 G.", rates),
        CheatChoice("cheat.points_rate", "Points gained", "T.Pts, E.Pts and S.Pts, on top of the difficulty. Each stops at 9,999.", rates),
        Head("Money and items"),
        CheatValue("Money", "Hold an arrow to change it faster, or select it to type an amount.", PM_CHEATS_V_MONEY, 100,
                   [] { return S().cheats.money; }, [] { return std::pair<int, int>(0, PM_CHEATS_MONEY_MAX); }, [](int v) { return Group(v) + " G"; }),
        CheatPick("Item", "The item the count below is for. Select it to find one by name.", &g_cheat_item, [] { return S().cheats.n_items; },
                  [](int i) { return std::string(S().cheats.n_items ? S().cheats.item[i].name : ""); }, CheatAskItem),
        CheatValue("Count", "How many of it you carry, up to 99.", PM_CHEATS_V_ITEM, 1, [] { return CheatItem().count; },
                   [] { return std::pair<int, int>(0, PM_CHEATS_STACK); }),
        Head("Characters"),
        CheatPick("Character", "The character the rows below are for. Select it to choose from a list.", &g_cheat_who, [] { return S().cheats.n_members; },
                  [](int i) { return std::string(S().cheats.n_members ? S().cheats.member[i].name : ""); }, CheatAskWho),
        CheatMember("Level", "Levels only go up, each with the stats and Skills it brings, as experience would give them.", PM_CHEATS_V_LEVEL, 1,
                    [](const PmCheatsMember& m) { return m.level; }, [](const PmCheatsMember& m) { return std::pair<int, int>(std::max(1, m.level), PM_CHEATS_LEVEL_MAX); }),
        CheatMember("HP", "Up to the character's most, with what they wear.", PM_CHEATS_V_HP, 1, [](const PmCheatsMember& m) { return m.hp; },
                    [](const PmCheatsMember& m) { return std::pair<int, int>(1, std::max(1, m.hp_max)); },
                    [of_two](int v) { return of_two(v, CheatWho().hp_max); }),
        CheatMember("EP", "Up to the character's most, with what they wear.", PM_CHEATS_V_EP, 1, [](const PmCheatsMember& m) { return m.ep; },
                    [](const PmCheatsMember& m) { return std::pair<int, int>(0, m.ep_max); },
                    [of_two](int v) { return of_two(v, CheatWho().ep_max); }),
        CheatMember("T.Pts", "Tech points, up to 9,999.", PM_CHEATS_V_TP, 10, [](const PmCheatsMember& m) { return m.points[0]; },
                    [](const PmCheatsMember&) { return std::pair<int, int>(0, PM_CHEATS_POINTS_MAX); }),
        CheatMember("E.Pts", "Ether points, up to 9,999.", PM_CHEATS_V_ETP, 10, [](const PmCheatsMember& m) { return m.points[1]; },
                    [](const PmCheatsMember&) { return std::pair<int, int>(0, PM_CHEATS_POINTS_MAX); }),
        CheatMember("S.Pts", "Skill points, up to 9,999.", PM_CHEATS_V_SP, 10, [](const PmCheatsMember& m) { return m.points[2]; },
                    [](const PmCheatsMember&) { return std::pair<int, int>(0, PM_CHEATS_POINTS_MAX); }),
    }});

    // ---- Achievements (ach_ui.cpp)
    const auto ach_user = [] { return AchOn() && AchNow().user[0]; };
    s.push_back({"Achievements", ic::kStar, {
        Toggle("achievements.enabled", "RetroAchievements", "Unlocks the achievements of the set at retroachievements.org as you play. Needs an account there and "
               "a connection. Casual mode only; nothing changes in the game."),
        Info("Account", "", AchAccount).If(AchOn),
        Act("Log in", "Your name and password at retroachievements.org. The password is sent there once and stored nowhere.", AchLogin)
            .If([ach_user] { return AchOn() && !ach_user() && AchNow().status != ACH_ST_LOGGING_IN; }),
        Act("Log out", "Forgets your login on this PC.", AchLogout).If(ach_user),
        Info("This game", "Shown in full on the Progress page.", AchSummary).If([] { return AchOn() && !AchSummary().empty(); }),
        Info("Last message", "", [] { return std::string(AchNow().message); }).If([] { return AchOn() && AchNow().message[0] && AchNow().status != ACH_ST_ACTIVE; }),
        Toggle("achievements.notices", "Unlock notices", "A notice with the badge at the top of the screen when you unlock one.").If(AchOn),
        Toggle("achievements.presence", "Share what you are doing", "Your profile on the site shows where you are in the game.").If(AchOn),
    }});
    s.push_back({"Mods", ic::kPackage, {}, ModsPane});

    // ---- About
    s.push_back({"About", ic::kInfo, {
        Info("Version", "", xsgmenu::Version),
        Toggle("game.update_check", "Check for updates", "At the title screen, asks this port's page on GitHub which version is the newest. Nothing about you, your PC or your game is sent, "
               "and nothing is downloaded: you get a note when there is a newer one."),
        Info("Newest version", "", UpdateLine),
        Act("Check now", "Asks once, also with the setting above off.", UpdateAsk),
        Act("Open the download page", "Opens the newest release in your browser.", UpdateOpen).If([] { return !UpdateNew().empty(); }),
        PathRow("game.iso", "Game disc image", "Your own copy of the game disc.", FileAsk::kOpen),
        Info("Settings file", "All settings are stored here. You can also edit it while the game is closed.", xsgcfg::Path),
        PathRow("game.screenshot_dir", "Screenshot folder", "Default: a folder named xsg in your Pictures folder.", FileAsk::kFolder),
        Act("Take screenshot", "Saves the scene without menus. F12 does the same while you play.", [] { Toast(("Saved " + xsgmenu::Screenshot() + ".").c_str(), false); }),
        Toggle("menu.advanced", "Show advanced settings", "Adds more technical options to every section."),
        Act("Restart game", "Some settings only apply after a restart.", [] {
            AskYes("Restart the game?", InGame() ? "Unsaved progress will be lost." : "", "Restart", [] { xsgmenu::Restart(); }, InGame());
        }),
    }});

    // ---- Essentials: what most players change, from the sections above, in one place
    const auto from = [&s](const char* section, const char* name) {
        for (const Section& x : s)
            if (!std::strcmp(x.name, section))
                for (const Row& r : x.rows)
                    if (!std::strcmp(r.name, name)) return r;
        std::fprintf(stderr, "page_system: no row %s > %s\n", section, name);
        return Head(name);
    };
    std::vector<Row> first = {
        Act("Find a setting", "Type a word from its name or from what it does, such as \"tearing\", \"subtitles\" or \"camera\".", Find),
        Head("Picture"),
        from("Graphics", "Graphics preset"), from("Display", "Display mode"), from("Display", "Window size"), from("Graphics", "Resolution"),
        from("Display", "Frame rate"), from("Display", "V-Sync"),
        Head("Sound"),
        from("Audio", "Master volume"), from("Audio", "Music volume"), from("Audio", "Voice volume"),
        Head("Play"),
        from("Gameplay", "Difficulty"), from("Gameplay", "Battle speed"), from("Gameplay", "Text speed"), from("Gameplay", "Text size"),
        from("Gameplay", "Camera mode"),
        Head("Controls"),
        from("Controls", "Confirm button"), from("Interface", "Control hints"),
        Act("Key bindings", "Every key and button, in Controls.", [] { Jump("Controls", "Key bindings"); }),
    };
    s.insert(s.begin(), Section{"Essentials", ic::kSparkle, std::move(first)});
    s.insert(s.begin() + 1, Section{"Search results", ic::kMagnifyingGlass, {}, nullptr, true});   // Find's; not in the column while empty

    // ---- the finer rows of a section behind its last one
    for (size_t i = 0; i < s.size(); ++i) {
        bool any = false;
        for (const Row& r : s[i].rows) any = any || r.advanced;
        if (!any) continue;
        Row more = Choice("", kMore, "Finer and more technical settings of this section. \"Show advanced settings\" in About shows them in every section.",
                          {{"0", "Hidden", ""}, {"1", "Shown", ""}});
        more.get = [i] { return std::string(Sections()[i].more ? "1" : "0"); };
        more.set = [i](const std::string& v) {
            Sections()[i].more = v == "1";
            g_follow = &Sections()[i].rows.back();
        };
        more.If([] { return !Advanced(); });
        s[i].rows.push_back(std::move(more));
    }
    return s;
}
std::vector<Section>& Sections() {
    static std::vector<Section> s = Make();
    return s;
}
bool Listed(const Section& s) { return s.pane || !s.rows.empty(); }

/* The section, and in it the first row under the heading `head` */
void Jump(const char* section, const char* head) {
    std::vector<Section>& all = Sections();
    for (size_t i = 0; i < all.size(); ++i) {
        if (std::strcmp(all[i].name, section)) continue;
        g_section = int(i), g_in_rows = true;
        for (size_t j = 0; j + 1 < all[i].rows.size(); ++j)
            if (all[i].rows[j].kind == Row::kHead && !std::strcmp(all[i].rows[j].name, head)) g_follow = &all[i].rows[j + 1];
        Sfx(PM_SFX_OK);
        return;
    }
}

/* Letters and digits alone, small: "V-Sync" is "vsync" */
std::string Plain(const std::string& t) {
    std::string o;
    for (const unsigned char ch : t)
        if (std::isalnum(ch)) o += char(std::tolower(ch));
    return o;
}
/* The rows that have every word of `q` in their name, what they do or their choices, under their sections' names */
void Seek(const std::string& q) {
    std::vector<std::string> words;
    for (size_t at = 0; at < q.size();) {
        const size_t end = std::min(q.find(' ', at), q.size());
        std::string w = Plain(q.substr(at, end - at));
        if (w.size() > 3 && w.back() == 's') w.pop_back();     // "subtitles" finds "Subtitle background"
        if (!w.empty()) words.push_back(w);
        at = end + 1;
    }
    if (words.empty()) return;
    std::vector<Section>& all = Sections();
    std::vector<Row> found;
    std::vector<std::string> had;
    for (size_t i = 2; i < all.size(); ++i) {   // past Essentials and the results: each row where it lives
        bool named = false;
        for (const Row& r : all[i].rows) {
            if (r.kind == Row::kHead || r.name == kMore || (r.shown && !r.shown())) continue;
            std::string hay = r.key + " " + r.name + " " + r.help + " " + r.cost;
            for (const Opt& o : r.opts) hay += std::string(" ") + o.label + " " + o.help;
            hay = Plain(hay);
            bool all_ = true;
            for (const std::string& w : words) all_ = all_ && hay.find(w) != std::string::npos;
            const std::string id = r.key + "/" + r.name;
            if (!all_ || std::find(had.begin(), had.end(), id) != had.end()) continue;   // Accessibility repeats some
            had.push_back(id);
            if (!named) found.push_back(Head(all[i].name)), named = true;
            found.push_back(r);
        }
    }
    if (found.empty()) {
        Toast(("No setting has \"" + q + "\" in it.").c_str(), true);
        return;
    }
    all[1].rows = std::move(found);
    g_section = 1, g_sel[1] = 0, g_list[1] = List(), g_in_rows = true;
}
void Find() {
    AskField("Find a setting", "A word from its name or from what it does.", "Find", false, 40, [](const std::string& q) {
        Seek(q);
    });
}

/* ------------------------------------------------------------- values */
std::string Value(const Row& r) { return r.get ? r.get() : xsgcfg::Get(r.key.c_str()); }
const xsgcfg::Meta* MetaOf(const Row& r) { return r.kind == Row::kBind || r.key.empty() ? nullptr : xsgcfg::Find(r.key.c_str()); }
void Put(const Row& r, const std::string& v) {
    if (v == Value(r)) return;
    if (r.set) r.set(v);
    else xsgcfg::Set(r.key.c_str(), v);
    if (const xsgcfg::Meta* m = MetaOf(r); m && !m->live) Toast("Restart the game to apply this.", false, false);
}
int OptOf(const Row& r, const std::string& v) {
    for (size_t i = 0; i < r.opts.size(); ++i)
        if (r.opts[i].value == v) return int(i);
    return -1;
}
std::string Shown(const Row& r, const std::string& v) {
    switch (r.kind) {
    case Row::kToggle:
    case Row::kChoice: {
        const int i = OptOf(r, v);
        return i >= 0 ? r.opts[size_t(i)].label : r.kind == Row::kToggle ? (v == "0" || v == "off" ? "Off" : "On") : r.key.empty() ? "Custom" : v;
    }
    case Row::kSlide: {
        const int n = std::atoi(v.c_str());
        if (r.zero && n <= r.lo) return r.zero;
        char b[32];
        std::snprintf(b, sizeof b, r.fmt, r.whole ? (n * 100 + r.whole / 2) / r.whole : n);
        return b;
    }
    case Row::kPath: return v.empty() ? "Default" : v;
    default: return v;
    }
}
bool Shows(const Row& r, bool more) { return (!r.advanced || more || Advanced()) && (!r.shown || r.shown()); }

/* The section's rows as they show now: no heading without rows under it. */
std::vector<const Row*> Visible(const Section& s) {
    std::vector<const Row*> v;
    for (const Row& r : s.rows) {
        if (!Shows(r, s.more)) continue;
        if (r.kind == Row::kHead && !v.empty() && v.back()->kind == Row::kHead) v.back() = &r;
        else v.push_back(&r);
    }
    while (!v.empty() && v.back()->kind == Row::kHead) v.pop_back();
    return v;
}

void Step(const Row& r, int dir) {
    if (r.kind == Row::kNumber) {
        static const Row* held;
        static double last;
        static int run;                     // steps in a row on it: every ten make a step ten times larger
        if (Waiting()) return;              // the last one is not in the snapshot yet
        run = held == &r && ui.t - last < 0.35 ? run + 1 : 0;
        held = &r, last = ui.t;
        const auto [lo, hi] = r.span();
        int64_t step = r.step;
        for (int k = run / 10; k > 0 && step * 20 < int64_t(hi) - lo; --k) step *= 10;
        const int n = r.num(), to = int(std::clamp<int64_t>(n + dir * step, lo, hi));
        if (to != n) g_way = dir, r.set(std::to_string(to)), Sfx(PM_SFX_MOVE);
        return;
    }
    const std::string v = Value(r);
    if (r.kind == Row::kSlide) {
        const int n = std::atoi(v.c_str()), to = std::clamp(n + dir * r.step, r.lo, r.hi);
        if (to != n) Put(r, std::to_string(to)), Sfx(PM_SFX_MOVE);
        return;
    }
    const int i = OptOf(r, v), n = int(r.opts.size());
    const int to = std::clamp(i < 0 ? 0 : i + dir, 0, n - 1);
    if (n && to != i) g_way = dir, Put(r, r.opts[size_t(to)].value), Sfx(PM_SFX_MOVE);
}

/* ------------------------------------------------------------- bindings */
#ifdef XSG_GPU_SDL
struct Cells { int code[3]; };   // two keys and a gamepad button, -1: none
Cells CellsOf(uint32_t mask) {
    return {{xsginput::KeyFor(mask), xsginput::KeyFor(mask, true), xsginput::PadButtonFor(mask)}};
}
std::string CellText(int cell, int code) { return code < 0 ? "" : cell < 2 ? xsginput::KeyLabel(code) : xsginput::PadLabel(code); }

const char* NameOf(uint32_t mask) {
    for (const Section& s : Sections())
        for (const Row& r : s.rows)
            if (r.kind == Row::kBind && r.mask == mask) return r.name;
    return "another button";
}

/* `code` is this action's now.  If it was another's, that one gets what this cell had: two presses swap two buttons. */
void Assign(int code) {
    const bool key = g_bind.kind == 1;
    const uint32_t mask = g_bind.mask;
    const bool fight = mask & xsginput::kFight;     // keys of their own: a key can do one thing there and another elsewhere
    uint32_t was = 0;
    for (auto& [c, m] : key ? xsginput::KeyBinds(fight) : xsginput::PadBinds())
        if (c == code) was = m;
    const int old = g_bind.old;
    const bool second = g_cell == 1, was_second = key && was && xsginput::KeyFor(was) != code;
    const auto set = [&](int c, uint32_t m, bool two) { key ? xsginput::SetKeyBind(c, m, fight, two) : xsginput::SetPadBind(c, m); };
    g_bind.kind = 0;
    Sfx(PM_SFX_OK);
    if (code == old) return;
    if (old >= 0) set(old, was && was != mask ? was : 0, was_second);
    set(code, mask, second);
    xsginput::SaveBinds();
    if (was && was != mask) {
        const std::string what = CellText(key ? 0 : 2, code), other = NameOf(was);
        Toast((old >= 0 ? other + " is on " + CellText(key ? 0 : 2, old) + " now." : what + " no longer does \"" + other + "\".").c_str(), false, false);
    }
}

/* The gamepad's part in the A.G.W.S. Battle goes by the pad's buttons (xsg_input.h FightPad). */
bool PadFollows(const Row& r) {
    if (g_cell < 2 || !(r.mask & xsginput::kFight)) return false;
    Toast("On a controller this follows the bindings of L1, R1, L2, R2, Confirm, Cancel and Menu.", false, false);
    return true;
}

void BindStart(const Row& r) {
    if (PadFollows(r)) return;
    g_bind.kind = g_cell < 2 ? 1 : 2;
    g_bind.mask = r.mask;
    g_bind.old = CellsOf(r.mask).code[g_cell];
    g_bind.t = ui.t;
    g_bind.name = r.name;
    Sfx(PM_SFX_OK);
}
void BindClear(const Row& r) {
    if (PadFollows(r)) return;
    const int code = CellsOf(r.mask).code[g_cell];
    if (code < 0) return;
    if (r.mask == xsginput::TargetMask("CIRCLE") && g_cell < 2 && CellsOf(r.mask).code[1] < 0) {
        Toast("Something has to confirm. Choose another key instead.", true);
        return;
    }
    g_cell < 2 ? xsginput::SetKeyBind(code, 0, r.mask & xsginput::kFight) : xsginput::SetPadBind(code, 0);
    xsginput::SaveBinds();
    Sfx(PM_SFX_BACK);
}
#else
void BindStart(const Row&) {}
void BindClear(const Row&) {}
#endif

/* The question for the new key, over the page */
void BindDraw() {
    if (!g_bind.kind) return;
    const double left = kBindTime - (ui.t - g_bind.t);
    if (left <= 0) { g_bind.kind = 0; Sfx(PM_SFX_BACK); return; }
    Fill({0, 0, ui.W, ui.H}, IM_COL32(3, 6, 12, 150));
    const std::string title = std::string(g_bind.kind == 1 ? "Press a key for \"" : "Press a button for \"") + g_bind.name + "\"";
    const float w = std::max(TextW(kHead, title.c_str()) + 96, 640.0f);
    const R r{(ui.W - w) * 0.5f, (ui.H - 190) * 0.5f, w, 190};
    Fill(r, IM_COL32(17, 25, 42, 252), 22);
    Fill({r.x, r.y, r.w, 4}, c::kGold);
    Text(kHead, r.x + 44, r.y + 58, c::kText, title.c_str(), kL, r.w - 88);
    char b[64];
    std::snprintf(b, sizeof b, "Esc or a click cancels. %d", int(left) + 1);
    Text(kBody, r.x + 44, r.y + 112, c::kText2, b);
    Fill({r.x + 44, r.y + 146, r.w - 88, 5}, c::kWell);
    Fill({r.x + 44, r.y + 146, (r.w - 88) * float(left / kBindTime), 5}, c::kGold);
}

/* ------------------------------------------------------------- drawing */
constexpr float kRowH = 54;

/* The right part of a row: what it is set to, and how to change it.  Every value ends at the same line, focused or not;
   what the focus adds stands around it. */
constexpr float kPad = 44;      // from there to the row's end: the right arrow's

float ChoiceW(const std::string& s, float room) { return std::min(TextW(kRow, s.c_str()), room); }

/* What a slider's bar leaves free for its value: the same whatever the value is, so the bar never moves */
float SlideRoom(const Row& r) {
    return std::max(92.0f, r.zero ? TextW(kRow, r.zero) + 24 : 0.0f);
}

void Control(const Row& r, const R& q, Look l, bool can) {
    const std::string v = Value(r);
    const ImU32 ink = InkOf(l == kCurrent ? kPlain : l, can), ink2 = Ink2Of(l, can);
    const bool focus = l == kFocus;
    const std::string s = Shown(r, v);
    switch (r.kind) {
    case Row::kToggle: {
        const bool on = xsgcfg::GetBool(r.key.c_str());
        const float t = Ease(Key(r.name, 1), on ? 1.0f : 0.0f, 24);
        const R sw{q.r() - 56, q.cy() - 14, 56, 28};
        Round(sw, focus ? Mix(Fade(c::kInk, 0.25f), c::kInk, t) : Mix(IM_COL32(255, 255, 255, 34), can ? c::kGold : c::kText3, t), 14);
        const float kx = sw.x + 14 + 28 * t;
        Disc(kx, sw.cy(), 10, focus ? Mix(c::kInk, c::kGold, t) : Mix(c::kText2, c::kInk, t));
        Text(kRow, sw.x - 16, q.cy(), on ? ink : ink2, on ? "On" : "Off", kRt);
        break;
    }
    case Row::kChoice: {
        const int i = OptOf(r, v), n = int(r.opts.size());
        const float room = q.w - 34, tw = ChoiceW(s, room), show = Ease(Key(r.name, 2), focus || (g_drag.empty() && Over({q.x, q.y, q.w + kPad, q.h})) ? 1.0f : 0.0f, 26);
        const float in = In(Key(r.name, 3, i + 1), 0.16f), keep = ui.a;
        if (show > 0.02f) {
            const float out = 5 * (1 - show);
            Icon(kIcoS, ic::kCaretLeft, q.r() - tw - 21 + out, q.cy(), Fade(ink, show * (i > 0 ? 1.0f : 0.28f)));
            Icon(kIcoS, ic::kCaretRight, q.r() + 21 - out, q.cy(), Fade(ink, show * (i < n - 1 ? 1.0f : 0.28f)));
        }
        ui.a *= in;
        Text(kRow, q.r() + (1 - in) * 16 * float(g_way), q.cy(), ink, s.c_str(), kRt, room);
        ui.a = keep;
        if (focus && n > 2 && n < 10)       // where it stands among them
            for (int k = 0; k < n; ++k) {
                const float w = 12;
                Fill({q.r() - float(n - k) * (w + 4) + 4, q.b() - 9, w, 3}, k == i ? c::kInk : Fade(c::kInk, 0.26f));
            }
        break;
    }
    case Row::kSlide: {
        const int n = std::atoi(v.c_str());
        const float t = Ease(Key(r.name, 4), float(n - r.lo) / float(std::max(1, r.hi - r.lo)), 30);
        const R bar{q.x + 14, q.cy() - 3, q.w - 14 - SlideRoom(r), 6};
        Text(kRow, q.r(), q.cy(), ink, s.c_str(), kRt);
        if (bar.w > 40) {
            const float grown = Ease(Key(r.name, 5), focus ? 1.0f : 0.0f, 22), rad = 8 + 3 * grown;
            Round(bar, focus ? Fade(c::kInk, 0.25f) : IM_COL32(255, 255, 255, 34), 3);
            Round({bar.x, bar.y, bar.w * t, bar.h}, focus ? c::kInk : can ? c::kGold : c::kText3, 3);
            Disc(bar.x + bar.w * t, q.cy(), rad, focus ? c::kInk : can ? c::kText : c::kText3);
            if (grown > 0.05f) Disc(bar.x + bar.w * t, q.cy(), rad * 0.45f * grown, c::kGold);
        }
        break;
    }
    case Row::kNumber: {
        const auto [lo, hi] = r.span();
        const int n = r.num();
        const float room = q.w - 34, tw = ChoiceW(s, room), show = Ease(Key(r.name, 2), focus || (g_drag.empty() && Over({q.x, q.y, q.w + kPad, q.h})) ? 1.0f : 0.0f, 26);
        if (show > 0.02f && can) {
            const float out = 5 * (1 - show);
            Icon(kIcoS, ic::kCaretLeft, q.r() - tw - 21 + out, q.cy(), Fade(ink, show * (n > lo ? 1.0f : 0.28f)));
            Icon(kIcoS, ic::kCaretRight, q.r() + 21 - out, q.cy(), Fade(ink, show * (n < hi ? 1.0f : 0.28f)));
        }
        Text(kRow, q.r(), q.cy(), can ? ink : ink2, can ? s.c_str() : "\xe2\x80\x93", kRt, room);
        break;
    }
    case Row::kAct: Icon(kIcoS, ic::kCaretRight, q.r() + 21 - 12 * (1 - Ease(Key(r.name, 6), focus ? 1.0f : 0.0f, 22)), q.cy(), ink2); break;
    case Row::kKeys: {
        float x = q.r();
        for (size_t end = s.size(); end != std::string::npos;) {
            const size_t tab = s.rfind('\t', end ? end - 1 : 0);
            const std::string one = s.substr(tab == std::string::npos ? 0 : tab + 1, end - (tab == std::string::npos ? 0 : tab + 1));
            x -= KeyCap(one.c_str(), 0, 0, 32, 0, false);
            KeyCap(one.c_str(), x, q.cy(), 32, focus ? c::kInk : c::kText);
            x -= 8;
            end = tab;
        }
        break;
    }
    case Row::kInfo: Text(kRow, q.r(), q.cy(), ink2, s.c_str(), kRt, q.w); break;   // in the face of the other rows' values
    default: {
        std::string p = s;
        for (size_t cut = 0; TextW(kLabel, p.c_str()) > q.w && (cut = p.find_first_of("/\\", 4)) != std::string::npos;)
            p = "\xe2\x80\xa6" + p.substr(cut);   // a path's end says more than its beginning
        Text(kLabel, q.r(), q.cy(), ink2, p.c_str(), kRt, q.w);
        if (r.kind == Row::kPath) Icon(kIcoS, ic::kFolderOpen, q.r() + 21, q.cy(), ink2);
        break;
    }
    }
}

/* A binding's three cells; returns the one clicked or -1. */
int BindCells(const Row& r, const R& q, Look l) {
    int clicked = -1;
#ifdef XSG_GPU_SDL
    const Cells cells = CellsOf(r.mask);
    const float w = (q.w - 16) / 3;
    for (int i = 0; i < 3; ++i) {
        const R b{q.x + float(i) * (w + 8), q.y + 7, w, q.h - 14};
        if (Clicked(b)) g_cell = clicked = i;
        const bool on = l == kFocus && i == g_cell;
        const bool lit = l != kPlain && Over(b);       // a click there asks for a key at once
        Fill(b, on ? c::kInk : l == kFocus ? Fade(c::kInk, lit ? 0.34f : 0.18f) : c::kWell, 7);
        if (lit && l != kFocus) Stroke(b, c::kText3, 1.5f, 7);
        const std::string t = CellText(i, cells.code[i]);
        if (t.empty()) { Text(kLabel, b.cx(), b.cy(), l == kFocus && !on ? Fade(c::kInk, 0.5f) : c::kText3, "\xe2\x80\x93", kC); continue; }
        if (i == 2) {           // the pad's own button, whatever is in use now
            const int was = xsgui::PromptFamily();
            if (was == 3) xsgui::PromptForce(xsginput::Layout());
            const float bw = PadButton(xsginput::PromptOfPadButton(cells.code[i]), 0, 0, 30, false);
            if (bw > 0) PadButton(xsginput::PromptOfPadButton(cells.code[i]), b.cx() - bw * 0.5f, b.cy(), 30);
            if (was == 3) xsgui::PromptForce(-1);
            if (bw > 0) continue;
            const std::string word = xsginput::PadLabel(cells.code[i], was);     // "Options": a word on the pad too
            KeyCap(word.c_str(), b.cx() - KeyCap(word.c_str(), 0, 0, 30, 0, false) * 0.5f, b.cy(), 30, l == kFocus && !on ? c::kInk : c::kText);
            continue;
        }
        const float k30 = KeyCap(t.c_str(), 0, 0, 30, 0, false);
        const float kh = k30 <= b.w - 10 ? 30 : std::max(22.0f, 30 * (b.w - 10) / k30);   // a long name (Backspace) on a smaller key, as a key
        const float kw = KeyCap(t.c_str(), 0, 0, kh, 0, false);
        if (kw <= b.w - 10) KeyCap(t.c_str(), b.cx() - kw * 0.5f, b.cy(), kh, l == kFocus && !on ? c::kInk : c::kText);
        else Text(kLabel, b.cx(), b.cy(), on ? c::kGold : l == kFocus ? c::kInk : c::kText, t.c_str(), kC, b.w - 14);
    }
#else
    (void)r, (void)q, (void)l;
#endif
    return clicked;
}

void Detail(R r, const Row& row) {
    Panel(r);
    R in = r.in(28, 28);
    const float come = In(Key("detail", int(std::strlen(row.name)), int(Key(row.name) & 0x7fffffff)), 0.16f), keep = ui.a;
    ui.a *= come;
    in.x += (1 - come) * 14;
    struct Back_ { float a; ~Back_() { ui.a = a; } } back_{keep};
    in.top(Para(kHead, in.x, in.y, in.w, c::kText, row.name, 2) + 14);
    if (const char* why = row.off ? row.off() : nullptr) {
        Icon(kIcoS, ic::kInfo, in.x + 13, in.y + 15, c::kWarn);
        in.top(std::max(30.0f, Para(kBody, in.x + 36, in.y, in.w - 36, c::kWarn, why, 3)) + 14);
    }
    if (*row.help) in.top(Para(kBody, in.x, in.y, in.w, c::kText2, row.help, 10) + 20);
    if (row.key == "display.hud_inset") {   // the window, small, with the HUD's parts where they stand now
        const float k = in.w / ui.W, x0 = in.x + ui.side * k, x1 = in.x + in.w - ui.side * k;
        const R w = in.top(ui.H * k, 24);
        Fill(w, c::kWell);
        Fill({x0, w.y + 8, 330 * k, 126 * k}, c::kGold), Fill({x0, w.b() - 8 - 220 * k, 420 * k, 200 * k}, c::kGold);
        Fill({x1 - 286 * k, w.b() - 8 - 286 * k, 286 * k, 286 * k}, c::kGold);
        Edge(w, 0);
    }
    const std::string v = Value(row);
    bool told = false;
    for (const Opt& o : row.opts) told = told || *o.help;
    if (told) {   // what each choice means: all of them where there is room
        float h = 0;
        for (const Opt& o : row.opts) h += 34 + (*o.help ? Para(kBody, 0, 0, in.w - 16, 0, o.help, 4, false) : 0) + 12;
        const bool all = h < in.h - 190;
        for (const Opt& o : row.opts) {
            const bool on = o.value == v;
            if (!all && !on) continue;
            const float ph = *o.help ? Para(kBody, 0, 0, in.w - 16, 0, o.help, 4, false) : 0;
            const R q = in.top(34 + ph, 12);
            Fill({q.x, q.y + 3, 3, q.h - 4}, on ? c::kGold : c::kLine);
            Text(kRowB, q.x + 16, q.y + 16, on ? c::kGold : c::kText, o.label, kL, q.w - 16);
            if (ph > 0) Para(kBody, q.x + 16, q.y + 34, q.w - 16, c::kText2, o.help, 4);
        }
        in.top(6);
    }
    const auto note = [&](const char* icon, const char* s, ImU32 col) {
        Icon(kIcoS, icon, in.x + 13, in.y + 15, col);
        in.top(std::max(30.0f, Para(kBody, in.x + 36, in.y, in.w - 36, c::kText2, s, 4)) + 12);
    };
    if (*row.cost) note(ic::kGauge, row.cost, c::kText3);
    if (const xsgcfg::Meta* m = MetaOf(row)) {
        if (!m->live) note(ic::kArrowsClockwise, "Applies after a restart.", c::kText3);
        if (row.kind != Row::kPath && row.kind != Row::kInfo && m->def != v) {
            const std::string std_ = "Default: " + Shown(row, m->def);
            Text(kLabel, in.x, r.b() - 34, c::kText3, std_.c_str(), kL, in.w);
        }
    }
}

/* What a press or a click on the row does. */
void Activate(const Row& r) {
    if (r.off && r.off()) { Toast(r.off(), true); return; }
    switch (r.kind) {
    case Row::kToggle: Put(r, xsgcfg::GetBool(r.key.c_str()) ? "0" : "1"); Sfx(PM_SFX_OK); break;
    case Row::kChoice: {
        const int i = OptOf(r, Value(r)), n = int(r.opts.size());
        Sfx(PM_SFX_OK);
        if (n == 2) { Put(r, r.opts[size_t(i == 0 ? 1 : 0)].value); break; }
        std::vector<std::string> names;
        for (const Opt& o : r.opts) names.push_back(o.label);
        AskChoice(r.name, names, [&r](int k) { Put(r, r.opts[size_t(k)].value); }, std::max(0, i));
        break;
    }
    case Row::kAct:
    case Row::kNumber:
    case Row::kPath: Sfx(PM_SFX_OK); r.act(); break;
    case Row::kBind: BindStart(r); break;
    default: break;
    }
}

void Rows(const R& area, const std::vector<const Row*>& rows) {
    const int n = int(rows.size());
    List& l = g_list[g_section];
    int& sel = g_sel[g_section];
    auto pick = [&](int i) { return i >= 0 && i < n && rows[size_t(i)]->kind != Row::kHead; };
    sel = std::clamp(sel, 0, std::max(0, n - 1));
    if (!pick(sel)) for (sel = 0; sel < n - 1 && !pick(sel); ++sel) {}
    bool keep = false;
    if (g_follow) {
        for (int i = 0; i < n; ++i)
            if (rows[size_t(i)] == g_follow) sel = i, keep = true;
        g_follow = nullptr;
    }
    if (g_in_rows) {
        const int was = sel;
        for (int d : {Hit(kUp) ? -1 : 0, Hit(kDown) ? 1 : 0})
            if (d) do sel = (sel + d + n) % n; while (!pick(sel));
        if (sel != was) Sfx(PM_SFX_MOVE), keep = true;
        const Row& r = *rows[size_t(sel)];
        const bool can = !(r.off && r.off());
        const int dir = Hit(kLeft) ? -1 : Hit(kRight) ? 1 : 0;
        if (dir && r.kind == Row::kBind) {
            const int to = std::clamp(g_cell + dir, 0, 2);
            if (to != g_cell) g_cell = to, Sfx(PM_SFX_MOVE);
        } else if (dir && can && (r.kind == Row::kChoice || r.kind == Row::kSlide || r.kind == Row::kNumber)) Step(r, dir);
        else if (dir && can && r.kind == Row::kToggle && xsgcfg::GetBool(r.key.c_str()) != (dir > 0)) Put(r, dir > 0 ? "1" : "0"), Sfx(PM_SFX_MOVE);
        if (Hit(kOk)) Activate(r);
        const xsgcfg::Meta* m = MetaOf(r);
        const bool changed = m && r.kind != Row::kInfo && xsgcfg::Get(r.key.c_str()) != m->def;
        if (r.kind == Row::kBind) {
            Hint(kOk, "Change");
            Hint(kAlt, "Clear");
            if (Hit(kAlt)) BindClear(r);
        } else {
            if (r.kind == Row::kPath) Hint(kOk, "Browse");
            else if (r.kind != Row::kInfo && r.kind != Row::kKeys && r.kind != Row::kSlide) Hint(kOk, r.kind == Row::kAct ? "Select" : "Change");
            if (changed) {
                Hint(kAlt, "Reset to default");
                if (Hit(kAlt)) Put(r, m->def), Sfx(PM_SFX_OK);
            }
        }
    }
    if (Over(area) && ui.nav.wheel != 0) l.target -= ui.nav.wheel * kRowH * 3;
    if (keep) {
        const float y = float(sel) * kRowH;
        const float above = sel == 1 || (sel > 0 && !pick(sel - 1)) ? kRowH : 0;   // its heading too
        if (y - above - kRowH * 0.5f < l.target) l.target = y - above;
        if (y + kRowH * 1.5f > l.target + area.h) l.target = y + kRowH * 1.5f - area.h;
    }
    const float room = std::max(0.0f, float(n) * kRowH - area.h);
    l.target = std::clamp(l.target, 0.0f, room);
    l.scroll += (l.target - l.scroll) * Follow(26);
    if (std::fabs(l.target - l.scroll) < 0.5f) l.scroll = l.target;
    l.scroll = std::clamp(l.scroll, 0.0f, room);

    if (!ui.nav.held) g_drag.clear();
    const float cw = std::clamp(area.w * 0.44f, 290.0f, 420.0f);
    PushClip({area.x - 2, area.y - 1, area.w + 4, area.h + 2});
    static int shown_of = -1;       // another section's rows come in anew
    if (shown_of != g_section) shown_of = g_section, l.seen = -10;
    ListFrame(l);
    const int first = std::max(0, int(l.scroll / kRowH));
    const float opaque = ui.a;
    for (int i = first; i < n; ++i) {
        const Row& r = *rows[size_t(i)];
        R q{area.x, area.y + float(i) * kRowH - l.scroll, area.w - (room > 0 ? 18 : 0), kRowH};
        if (q.y >= area.b()) break;
        ui.a = opaque * ListIn(l, i - first, &q);
        if (r.kind == Row::kHead) {
            bool binds = false;                     // of the rows under it, some are keys
            for (int j = i + 1; j < n && rows[size_t(j)]->kind != Row::kHead; ++j) binds = binds || rows[size_t(j)]->kind == Row::kBind;
            Heading(q.x + 16, q.b() - 19, r.name, binds ? 0 : q.w - 32);
            if (binds) {
                static const char* const k[] = {"Primary", "Secondary", "Controller"};
                const float x = q.r() - 16 - cw, w = (cw - 16) / 3;
                for (int j = 0; j < 3; ++j) Text(kMicro, x + float(j) * (w + 8) + w * 0.5f, q.b() - 19, c::kText3, k[j], kC);
            }
            continue;
        }
        const R hot = q.in(0, 2);
        const bool over = area.has(ui.nav.mouse) && Over(hot), chosen = g_in_rows && i == sel;
        if (over && ui.nav.click) sel = i, g_in_rows = true;
        const Look look = i == sel ? (g_in_rows ? kFocus : kCurrent) : over && g_drag.empty() && !l.dragging ? kHover : kPlain;
        const bool can = !(r.off && r.off());
        Slab(hot, look);
        const R ctl{q.r() - (r.kind == Row::kBind ? 16 : kPad) - cw, q.y, cw, q.h};
        const bool arrows = r.kind == Row::kChoice || r.kind == Row::kNumber;
        const float text = arrows ? ctl.r() - 48 - ChoiceW(Shown(r, Value(r)), cw - 34) : ctl.x;    // the name has what the value leaves
        Text(kRow, q.x + 16, q.cy(), InkOf(look == kCurrent ? kPlain : look, can), r.name, kL, text - q.x - 28);
        if (r.kind == Row::kBind) {
            if (BindCells(r, ctl, look) >= 0 && over) BindStart(r);
            continue;
        }
        Control(r, ctl, look, can);
        if (!over && g_drag != r.name) continue;
        if (r.kind == Row::kSlide && can) {   // press or drag on the bar
            const R bar{ctl.x + 14, q.y, ctl.w - 14 - SlideRoom(r), q.h};
            if (Clicked(bar.in(-10, 0))) g_drag = r.name;
            if (g_drag == r.name) {
                const float t = std::clamp((ui.nav.mouse.x - bar.x) / bar.w, 0.0f, 1.0f);
                Put(r, std::to_string(std::clamp(r.lo + int(std::lround(t * float(r.hi - r.lo) / float(r.step))) * r.step, r.lo, r.hi)));
            }
        } else if (ui.nav.click && over) {
            const float x = ui.nav.mouse.x;
            const float left = ctl.r() - ChoiceW(Shown(r, Value(r)), cw - 34) - 4;      // the two arrows beside the value
            if (arrows && can && x >= left - 36 && x < left) Step(r, -1);
            else if (arrows && can && x >= ctl.r()) Step(r, 1);
            else {             // on what it is set to: changes it; on its name: chooses the row, to read what it does
                const float set = arrows ? left : r.kind == Row::kToggle ? ctl.r() - 120 : r.kind == Row::kAct ? q.x : ctl.x;
                if (chosen || x >= set) Activate(r);
                else Sfx(PM_SFX_MOVE);
            }
        }
    }
    ui.a = opaque;
    PopClip();
    ListScrollbar(l, area, kRowH, n);
}

/* ------------------------------------------------------------- the left column */
/* A scene of the Theater plays (pm_theater.h): there is nothing to lose. */
void ToTitle() {
    Send(Cmd{PM_CORE_TITLE}, [](const PmReply& r) { if (r.code == PM_OK) CloseMenu(); });
}
void QuitTitle() { AskYes("Quit to title?", "Unsaved progress will be lost.", "Quit", ToTitle, true); }

struct Entry { const char* name; const char* icon; int section; void (*act)(); bool gap; };
void Column(const R& r) {
    std::vector<Entry> e;
    const bool alone = S().core.screen == PM_SCREEN_SYSTEM, paused = alone && InGame();   // paused: the pause page has the ways out
    if (alone && !paused) e.push_back({"Back", ic::kPlay, -1, CloseMenu, false});
    const std::vector<Section>& s = Sections();
    for (size_t i = 0; i < s.size(); ++i)
        if (Listed(s[i])) e.push_back({s[i].name, s[i].icon, int(i), nullptr, alone && !paused && e.size() == 1});
    bool gap = true;
    if (!alone && InGame() && xsgui::PhotoReady(true)) e.push_back({"Photo mode", ic::kImage, -1, xsgui::PhotoLater, gap}), gap = false;
    if (xsgmenu::RestartPending()) e.push_back({"Restart now", ic::kArrowsClockwise, -1, [] { Sections().back().rows.back().act(); }, gap}), gap = false;
    if (!paused) {
        if (InTheater()) e.push_back({"Back to the Theater", ic::kHouse, -1, ToTitle, gap}), gap = false;
        else if (InGame()) e.push_back({"Quit to title", ic::kHouse, -1, QuitTitle, gap}), gap = false;
        e.push_back({"Quit to desktop", ic::kSignOut, -1, QuitDesktop, gap});
    }

    const int n = int(e.size());
    if (Entered()) {
        g_col = 0;
        for (int i = 0; i < n && !alone; ++i) if (e[size_t(i)].section == g_section) g_col = i;
    }
    g_col = std::clamp(g_col, 0, n - 1);
    const int was = g_section;
    // the shoulder buttons go through the sections from anywhere; without the menu's tabs both pairs do
    const int turn = (Hit(kNextSub) || (alone && Hit(kNext)) ? 1 : 0) - (Hit(kPrevSub) || (alone && Hit(kPrev)) ? 1 : 0);
    if (turn)
        do g_section = (g_section + turn + int(s.size())) % int(s.size());
        while (!Listed(s[size_t(g_section)]));
    if (turn || g_in_rows)
        for (int i = 0; i < n; ++i) if (e[size_t(i)].section == g_section) g_col = i;
    if (turn) Sfx(PM_SFX_MOVE);
    int act = -1;
    if (!g_in_rows) {
        const int at = g_col;
        if (Hit(kUp)) g_col = (g_col + n - 1) % n;
        if (Hit(kDown)) g_col = (g_col + 1) % n;
        if (g_col != at) Sfx(PM_SFX_MOVE);
        if (Hit(kOk) || (Hit(kRight) && e[size_t(g_col)].section >= 0)) act = g_col;
    }
    Panel(r);
    float y = r.y + 12;
    // the entries share the column's height (fifteen of them ran past its foot); a larger text size only as far as it fits
    int gaps = 0;
    for (const Entry& x : e) gaps += x.gap;
    const float step = std::min((r.h - 24 - 19 * float(gaps)) / float(n), 58.0f);
    float line;
    {
        const TextScale own(1);
        line = LineH(kRow);
    }
    const TextRoom room((step - 8) / line);
    for (int i = 0; i < n; ++i) {
        const Entry& x = e[size_t(i)];
        if (x.gap) { Line(r.x + 20, y + 9, r.r() - 20, y + 9, c::kLine); y += 19; }
        const R q{r.x + 10, y, r.w - 20, step - 4};
        y += step;
        if (Clicked(q)) g_col = act = i, g_in_rows = false;
        const Look l = g_col == i ? (g_in_rows ? kCurrent : kFocus) : Over(q) ? kHover : kPlain;
        Slab(q, l);
        Icon(kIcoS, x.icon, q.x + 26, q.cy(), InkOf(l));
        Text(kRow, q.x + 52, q.cy(), InkOf(l), x.name, kL, q.w - 62);
    }
    if (e[size_t(g_col)].section >= 0) g_section = e[size_t(g_col)].section;
    if (g_section != was) g_drag.clear();
    if (act >= 0) {
        if (e[size_t(act)].section < 0) e[size_t(act)].act();
        else if (!ui.nav.click) g_in_rows = true, Eat(), Sfx(PM_SFX_OK);   // a click only shows the section
    }
    if (!g_in_rows) Hint(kOk, e[size_t(g_col)].section >= 0 ? "Open" : "Choose");
}

}  // namespace

bool InTheater() { return S().core.screen == PM_SCREEN_SYSTEM && S().core.arg == 2; }
void QuitToTitle() { InTheater() ? ToTitle() : QuitTitle(); }
void QuitDesktop() {
    const bool loses = InGame() && !InTheater();
    AskYes("Quit to desktop?", loses ? "Unsaved progress will be lost." : "", "Quit", [] { xsgmenu::Quit(); }, loses);
}
bool RestartPending() { return xsgmenu::RestartPending(); }
void RestartNow() { Sections().back().rows.back().act(); }
const char* SysTitle() { return g_paused ? PauseTitle() : "Settings"; }

void ApplyLook(const char* value) {
    for (const Look_& l : kLooks)
        if (!std::strcmp(value, l.value))
            for (auto& kv : l.kv)
                if (kv[0] && !(eg::card::Why() && !std::strcmp(kv[0], "renderer.engine"))) xsgcfg::Set(kv[0], kv[1]);   // (a card the engine cannot use)
}

const char* LookName() {
    const std::string v = LookNow();
    for (const Opt& o : kLookRows)
        if (o.value == v) return o.label;
    return nullptr;
}

/* Output device: the system default, the devices there are, and the one chosen while it is not there. */
void OutputDevices() {
    static Row* row;
    static unsigned seen = ~0u;
    static std::string chosen;
    static std::vector<std::string> names;   // (the labels point into these)
    if (!row)
        for (Section& s : Sections())
            for (Row& r : s.rows)
                if (r.key == "audio.device") row = &r;
    const std::string want = xsgcfg::Get("audio.device");
    if (!row || (seen == xsgaudio::DevicesVersion() && want == chosen)) return;
    seen = xsgaudio::DevicesVersion(), chosen = want;
    names = xsgaudio::Devices();
    row->opts = {{"", "System default", "Follows the system's choice, also when it changes."}};
    for (const std::string& n : names) row->opts.push_back({n, n.c_str(), ""});
    if (!want.empty() && std::find(names.begin(), names.end(), want) == names.end())
        row->opts.push_back({want, chosen.c_str(), "Not connected. The system default plays until it is back."});
}

void PageSystem(const R& body) {
    OutputDevices();
    const bool pause = S().core.screen == PM_SCREEN_SYSTEM && InGame();     // over a running game: the pause page first
    if (Entered()) g_in_rows = false, g_bind.kind = 0, g_drag.clear(), g_paused = pause;
    if (g_paused) {
        const PauseGo go = PausePage(body);
        if (go == PauseGo::kStay) return;
        g_paused = false, g_view_t = ui.t, g_in_rows = false, g_col = 0, g_section = 0;
        if (go == PauseGo::kBindings) Jump("Controls", "Key bindings");
        return;
    }
    const float come = Smooth(float(ui.t - g_view_t) / 0.16f), keep = ui.a;
    struct Back_ { float a; ~Back_() { ui.a = a; } } back_{keep};
    ui.a *= come;
    if (g_bind.kind) {
        if (Back() || ui.nav.click) g_bind.kind = 0, Eat(), Sfx(PM_SFX_BACK);     // Esc is BindKey's
        else ui.block = true;
    }
    for (Row& r : Sections()[size_t(g_section)].rows)
        if (r.list) r.opts = r.list();
    R b = body;
    b.x += (1 - come) * 18;
    const R left = b.left(std::clamp(b.w * 0.165f, 238.0f, 290.0f), 20);
    Column(left);
    const std::vector<const Row*> rows = Visible(Sections()[size_t(g_section)]);
    const R detail = b.right(std::clamp(b.w * 0.33f, 330.0f, 480.0f), 20);
    Panel(b);
    if (Sections()[size_t(g_section)].pane) Sections()[size_t(g_section)].pane(b.in(12, 12), detail, g_in_rows);
    else {
        Rows(b.in(12, 12), rows);
        if (!AchOn() && !std::strcmp(Sections()[size_t(g_section)].name, "Achievements")) {   // one switch alone over an empty page
            R e = b.in(12, 12);
            e.top(float(rows.size()) * kRowH);
            Empty(e, ic::kStar, "Achievements unlock as you play once this is on.");
            Text(kLabel, e.cx(), e.cy() + 66, c::kText3, "They show on the Progress page, each with its badge.", kC, e.w - 40);
        }
    }
    if (!rows.empty()) Detail(detail, *rows[size_t(std::clamp(g_sel[g_section], 0, int(rows.size()) - 1))]);
    if (g_in_rows) {
        Hint(kBack, "Back");
        if (Back()) g_in_rows = false;
    } else {
        if (pause) {                // to the pause page, not out
            Hint(kBack, "Back");
            if (Back()) g_paused = true, PauseBack();
        }
        Hint(kAlt, "Find a setting");
        if (Hit(kAlt) && !ui.block) Find();
    }
    Hint(kNextSub, "Next section");
    BindDraw();
}

/* ------------------------------------------------------------- from the shell: the input while a binding waits */
bool BindWaiting() { return g_bind.kind != 0; }
bool BindKey(int scancode) {
    if (!g_bind.kind) return false;
#ifdef XSG_GPU_SDL
    if (scancode == SDL_SCANCODE_ESCAPE) { g_bind.kind = 0; Sfx(PM_SFX_BACK); return true; }
    if (g_bind.kind != 1) return true;
    static const struct { SDL_Scancode sc; const char* why; } kTaken[] = {
        {SDL_SCANCODE_TAB, "Tab is fast-forward."}, {SDL_SCANCODE_F1, "F1 opens this screen."}, {SDL_SCANCODE_F5, "F5 is quick save."},
        {SDL_SCANCODE_F9, "F9 is quick load."}, {SDL_SCANCODE_F10, "F10 is the performance overlay."},
        {SDL_SCANCODE_F12, "F12 takes a screenshot."},
    };
    for (auto& k : kTaken)
        if (k.sc == scancode) { Toast(k.why, true); return true; }
    Assign(scancode);
#else
    (void)scancode;
#endif
    return true;
}
bool BindPad(uint32_t pressed) {
    if (!g_bind.kind) return false;
#ifdef XSG_GPU_SDL
    if (g_bind.kind == 2 && pressed)
        for (int i = 0; i < 32; ++i)
            if ((pressed >> i) & 1) {   // the triggers are bits 30 and 31 here, buttons of their own in the bindings
                Assign(i == 30 ? int(SDL_GAMEPAD_BUTTON_COUNT) : i == 31 ? int(SDL_GAMEPAD_BUTTON_COUNT) + 1 : i);
                break;
            }
#else
    (void)pressed;
#endif
    return true;
}

}  // namespace pcui
