/* The native PC UI: System.  Every setting of the port that a player can use, the game's own options that still
 * mean something, the bindings, and the ways out.  It is the last page of the game's menu, and a screen of its own
 * over whatever the game is doing (pcui.cpp SystemAsk).
 *
 * The settings are rows in tables below; settings.ini holds them (menu/cfg.h), except for the game's, which are in
 * the save (pm_options.h).  The left column has the focus first when the screen opens by itself: the sections, and
 * under them quitting. */
#include "ach.h"
#include "aloud.h"
#include "app.h"

#include "controls.h"
#include "file_dialog.h"
#include "pad_setup.h"
#include "pause.h"
#include "pcui.h"
#include "update.h"
#include "../menu/cfg.h"
#include "../menu/menu.h"
#include "../deck.h"
#include "../engine/eg_card.h"
#include "../engine/eg_hdr.h"
#include "../engine/eg_picture.h"
#include "../engine/eg_surface.h"
#include "../drawn_by.h"
#include "../monitor.h"
#include "../picture_shape.h"
#include "../ui/photo.h"
#include "../ui/prompts.h"
#include "../xsg_input.h"
#include "../audio.h"
#include "xsg_lang.h"
#define XSG_ISO_SAY TF   // its messages in the player's language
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

struct Opt { std::string value; const char* label; const char* help; const char* ctx = nullptr; };   // ctx: where one English label has two uses
const char* Label(const Opt& o) { return o.ctx ? C_(o.ctx, o.label) : _(o.label); }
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
const Row* g_follow;        // the focus goes to this row when its section shows next (it moved, or a link leads to it)
bool g_paused;              // the pause page shows (page_pause.cpp), not the settings
double g_view_t = -10;      // when the settings came in from it
constexpr char kMore[] = N_("Advanced settings");   // each section's last row, while it has hidden ones
#ifdef __APPLE__   // a Mac keeps F11 to show the desktop, and its F keys are media keys without fn
constexpr const char* kFullscreenKeys = N_("Control + Command + F, the window's green button or Option + Return switches at any time.");
constexpr const char* kFullscreenToo = N_("Control + Command + F, the green button and Option + Return do the same. The Mac may keep F11 to show the desktop.");
constexpr const char* kSettingsWhy = N_("Opens this screen at any time, as Command + , does. Hold fn for the F keys. On a controller: View, Share or Minus.");
#else
constexpr const char* kFullscreenKeys = N_("F11 or Alt + Enter switches at any time.");
constexpr const char* kFullscreenToo = N_("Alt + Enter does the same.");
constexpr const char* kSettingsWhy = N_("Opens this screen at any time. On a controller: View, Share or Minus.");
#endif
/* What reads aloud on each system: nothing is shipped for it */
#if defined(_WIN32)
constexpr const char* kAloudHow = N_("Reads what has the focus, the page that opens, questions and messages, and in fights whose turn it is and the target. "
                                     "JAWS speaks it when it runs, else the Windows voice. H or the left stick's button reads the hints.");
#elif defined(__APPLE__)
constexpr const char* kAloudHow = N_("Reads what has the focus, the page that opens, questions and messages, and in fights whose turn it is and the target. "
                                     "VoiceOver speaks it when it is on, else the Mac's voice. H or the left stick's button reads the hints.");
#else
constexpr const char* kAloudHow = N_("Reads what has the focus, the page that opens, questions and messages, and in fights whose turn it is and the target. "
                                     "Needs speech-dispatcher, which Orca uses too. H or the left stick's button reads the hints.");
#endif

bool InGame() { return S().core.screen == PM_SCREEN_CAMP || (S().core.screen == PM_SCREEN_SYSTEM && S().core.arg); }
bool Advanced() { return xsgcfg::GetBool("menu.advanced"); }

/* ------------------------------------------------------------- the rows */
Row Head(const char* name) { Row r; r.name = name; return r; }
Row Toggle(const char* key, const char* name, const char* help) {
    Row r;
    r.kind = Row::kToggle, r.key = key, r.name = name, r.help = help;
    r.opts = {{"0", N_("Off"), ""}, {"1", N_("On"), ""}};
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
    r.opts = id == PM_OPT_SOUND ? std::vector<Opt>{{"0", N_("Stereo"), ""}, {"1", N_("Mono"), ""}} : std::vector<Opt>{{"0", N_("On"), ""}, {"1", N_("Off"), ""}};
    r.get = [id] { return std::to_string(S().options.option[id].value); };
    r.set = [id](const std::string& v) {
        Cmd k{PM_OPTIONS_SET};
        k.arg[0] = id;
        k.arg[1] = std::atoi(v.c_str());
        Send(k);
    };
    r.off = [] { return InGame() ? nullptr : N_("Stored in each save. Start or load a game first."); };
    return r;
}

/* The cheats (pm_cheats.h, [cheat]): before the first one of a game, a word on what it does to its saves */
void CheatWarned(std::function<void()> fn) {
    if (S().cheats.used) { fn(); return; }
    AskYes(_("Use cheats?"), _("Saves you make from now on are marked as made with cheats, and so is every game loaded from them. Achievements unlock nothing in a marked game."), _("Use cheats"), fn);
}
Row Cheat(int op, const char* name, const char* help) {
    Row r = Act(name, help, [op] {
        CheatWarned([op] { Send(Cmd{op}, [](const PmReply& p) { if (p.code == PM_OK && p.msg[0]) Toast(p.msg, false); }); });
    });
    r.off = [op] {
        return !InGame() ? N_("Start or load a game first.") : S().cheats.fight && op != PM_CHEATS_HEAL ? N_("Not during a fight.") : nullptr;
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
        AskField(_(name), TS("A number from %s to %s.", Group(lo).c_str(), Group(hi).c_str()), _("Set"), false, 16, [put](const std::string& t) {
            long long v = 0;
            bool any = false;
            for (const char ch : t)
                if (ch >= '0' && ch <= '9') v = std::min(v * 10 + (ch - '0'), 9999999999ll), any = true;
                else if (ch != ',' && ch != '.' && ch != ' ' && ch != 'G' && ch != 'g') { any = false; break; }
            if (!any) { Toast(_("Type a number."), true); return; }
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
const char* CheatEditOff() { return !InGame() ? N_("Start or load a game first.") : S().cheats.fight ? N_("Not during a fight.") : nullptr; }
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
    r.off = [what, item] { return CheatEditOff() ? CheatEditOff() : what != PM_CHEATS_V_MONEY && !(item ? CheatItem().id : CheatWho().id) ? N_("Nothing to choose.") : nullptr; };
    return r;
}
/* The character or the item the rows under it edit: the arrows go through them, Confirm lists or finds one */
Row CheatPick(const char* name, const char* help, int* sel, std::function<int()> count, std::function<std::string(int)> label,
              std::function<void()> ask) {
    Row r = Number(name, help, 1, [sel, count] { return std::clamp(*sel, 0, std::max(0, count() - 1)); },
                   [count] { return std::pair<int, int>(0, std::max(0, count() - 1)); }, [sel](int v) { *sel = v; }, std::move(label));
    r.act = std::move(ask);
    r.off = [count] { return CheatEditOff() ? CheatEditOff() : count() ? nullptr : N_("Nothing to choose."); };
    return r;
}
void CheatAskWho() {
    const PmCheats& c = S().cheats;
    std::vector<std::string> names;
    for (int i = 0; i < c.n_members; ++i) names.push_back(c.member[i].name);
    AskChoice(_("Character"), names, [](int k) { g_cheat_who = k; }, std::clamp(g_cheat_who, 0, std::max(0, c.n_members - 1)));
}
void CheatAskItem() {
    AskField(_("Find an item"), _("A word from its name."), _("Find"), false, 40, [](const std::string& q) {
        const PmCheats& c = S().cheats;
        const std::string want = Plain(q);
        for (int k = 1; k <= c.n_items && !want.empty(); ++k) {     // from the one after the chosen: the next match
            const int i = (g_cheat_item + k) % c.n_items;
            if (Plain(c.item[i].name).find(want) != std::string::npos) { g_cheat_item = i; return; }
        }
        Toast(_("No item has that in its name."), true);
    });
}
Row CheatMember(const char* name, const char* help, int what, int step, std::function<int(const PmCheatsMember&)> of,
                std::function<std::pair<int, int>(const PmCheatsMember&)> span, std::function<std::string(int)> show = nullptr) {
    return CheatValue(name, help, what, step, [of] { return of(CheatWho()); }, [span] { return span(CheatWho()); }, std::move(show));
}

/* Whole looks: the settings each one sets.  The row shows "Custom" when they match none. */
struct Look_ { const char* value; const char* kv[36][2]; };
const Look_ kLooks[] = {
    /* First: Standard's keys are among its own.  native_scale differs from Standard's, so that choosing Standard after it says so. */
    {"deck", {{"renderer.engine", "new"}, {"renderer.resolution", "100"}, {"renderer.native_scale", "2"},
              {"display.widescreen", "auto"}, {"renderer.shadows", "0"}, {"renderer.ao", "0"}, {"renderer.textures", "original"},
              {"display.frame_rate", "original"}, {"display.crt", "off"}, {"renderer.soft_particles", "0"}, {"renderer.antialiasing", "1"}, {"renderer.glow", "0"}, {"renderer.bounce_light", "0"}, {"renderer.sharpen", "0"}, {"renderer.rim_light", "0"},
              {"renderer.reflections", "0"}, {"renderer.depth_of_field", "0"}, {"renderer.color_grade", "0"}, {"renderer.haze", "0"}, {"renderer.surface_detail", "0"},
               {"renderer.character_light", "0"}, {"renderer.character_shine", "0"}, {"renderer.relief", "0"}, {"renderer.effect_light", "0"}, {"renderer.light_beams", "0"}, {"renderer.distance_blur", "0"}}},
    {"pc", {{"renderer.engine", "new"}, {"renderer.resolution", "auto"}, {"renderer.native_scale", "auto"}, {"display.widescreen", "auto"}, {"renderer.shadows", "0"},
            {"renderer.ao", "0"}, {"renderer.textures", "original"}, {"display.crt", "off"}, {"renderer.soft_particles", "0"},
            {"renderer.antialiasing", "1"}, {"renderer.glow", "0"}, {"renderer.bounce_light", "0"}, {"renderer.sharpen", "0"}, {"renderer.rim_light", "0"},
              {"renderer.reflections", "0"}, {"renderer.depth_of_field", "0"}, {"renderer.color_grade", "0"}, {"renderer.haze", "0"}, {"renderer.surface_detail", "0"},
               {"renderer.character_light", "0"}, {"renderer.character_shine", "0"}, {"renderer.relief", "0"}, {"renderer.effect_light", "0"}, {"renderer.light_beams", "0"}, {"renderer.distance_blur", "0"}}},
    {"plus", {{"renderer.engine", "new"}, {"renderer.resolution", "auto"}, {"renderer.native_scale", "auto"}, {"display.widescreen", "auto"}, {"renderer.shadows", "60"},
              {"renderer.ao", "0"}, {"renderer.textures", "original"}, {"display.crt", "off"}, {"renderer.soft_particles", "0"},
              {"renderer.antialiasing", "2"}, {"renderer.glow", "0"}, {"renderer.bounce_light", "0"}, {"renderer.sharpen", "0"}, {"renderer.rim_light", "0"},
              {"renderer.reflections", "0"}, {"renderer.depth_of_field", "0"}, {"renderer.color_grade", "0"}, {"renderer.haze", "0"}, {"renderer.surface_detail", "0"},
               {"renderer.character_light", "0"}, {"renderer.character_shine", "0"}, {"renderer.relief", "0"}, {"renderer.effect_light", "0"}, {"renderer.light_beams", "0"}, {"renderer.distance_blur", "0"}}},
    /* Before Ultra: Ultra's keys and the additions that change the game's look (glow, bounce light, sharpening, rim light) */
    /* every effect on, the shadows and the occlusion deeper than Ultra's */
    {"remastered", {{"renderer.engine", "new"}, {"renderer.resolution", "auto"}, {"renderer.native_scale", "auto"}, {"display.widescreen", "auto"}, {"renderer.shadows", "75"},
                    {"renderer.ao", "65"}, {"renderer.textures", "enhanced"}, {"renderer.sky", "enhanced"}, {"display.crt", "off"}, {"renderer.soft_particles", "1"},
                    {"renderer.antialiasing", "3"}, {"renderer.light_quality", "full"}, {"renderer.texture_filter", "smooth"}, {"renderer.glow", "35"},
                    {"renderer.bounce_light", "40"}, {"renderer.sharpen", "40"}, {"renderer.rim_light", "50"},
                    {"renderer.reflections", "40"}, {"renderer.depth_of_field", "50"}, {"renderer.color_grade", "50"}, {"renderer.haze", "40"}, {"renderer.surface_detail", "60"},
                    {"renderer.character_light", "80"}, {"renderer.character_shine", "60"}, {"renderer.relief", "50"}, {"renderer.effect_light", "60"}, {"renderer.light_beams", "60"}, {"renderer.distance_blur", "50"}, {"renderer.character_shading", "1"}}},
    {"ultra", {{"renderer.engine", "new"}, {"renderer.resolution", "auto"}, {"renderer.native_scale", "auto"}, {"display.widescreen", "auto"}, {"renderer.shadows", "60"},
               {"renderer.ao", "50"}, {"renderer.textures", "enhanced"}, {"renderer.sky", "enhanced"}, {"display.crt", "off"}, {"renderer.soft_particles", "1"},
               {"renderer.antialiasing", "2"}, {"renderer.glow", "0"}, {"renderer.bounce_light", "0"}, {"renderer.sharpen", "0"}, {"renderer.rim_light", "0"},
              {"renderer.reflections", "0"}, {"renderer.depth_of_field", "0"}, {"renderer.color_grade", "0"}, {"renderer.haze", "0"}, {"renderer.surface_detail", "0"},
               {"renderer.character_light", "0"}, {"renderer.character_shine", "0"}, {"renderer.relief", "0"}, {"renderer.effect_light", "0"}, {"renderer.light_beams", "0"}, {"renderer.distance_blur", "0"}}},
    /* The PS2 chip draws 4:3 and no shadows whatever widescreen and shadows say: not asked, so that the card check's fallback to it (xsg_gpu.cpp) shows as Original */
    {"ps2", {{"renderer.engine", "ps2"}, {"display.aspect", "4:3"}, {"display.crt", "off"}}},
    {"tv", {{"renderer.engine", "ps2"}, {"display.aspect", "4:3"}, {"display.crt", "consumer"}}},
};
const Opt kLookRows[] = {
    {"pc", N_("Standard"), N_("The game's own look, sharp and in widescreen.")},
    {"plus", N_("High"), N_("Adds dynamic shadows and finer edge smoothing.")},
    {"ultra", N_("Ultra"), N_("For strong graphics cards: dynamic shadows, ambient occlusion, sharper textures, the enhanced sky, soft effects and finer edge smoothing.")},
    {"remastered", N_("Remastered"), N_("Everything on, past Ultra: characters lit by the room, light beams, spells that light what is near, relief, glow, reflections and depth of field.")},
    {"ps2", N_("Original"), N_("Exactly the image the PS2 produced, in 4:3.")},
    {"tv", N_("Original with CRT filter"), N_("The same, as seen on a tube television.")},
    {"deck", N_("Steam Deck"), N_("Light on the battery: your display's resolution, the original frame rate, no shadows, occlusion or enhanced textures.")}};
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
        AskFile(what, {{XSG_ISO_FILTER_NAME, XSG_ISO_FILTER_EXT}, {_("All files"), "*"}}, xsgcfg::Get(k.c_str()),
                [k, iso](const std::string& path, const std::string& error) {
                    if (path.empty()) {
                        if (!error.empty()) Toast(TS("The file dialog could not open: %s", error.c_str()).c_str(), true);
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
    const auto crt = [] { return xsgcfg::Get("display.crt") == "off" ? N_("The CRT filter is off.") : nullptr; };
    const auto hdr_screen = [] { return eg::hdr::ScreenOn(); };
    const auto hdr_on = [] { return eg::hdr::On() != eg::hdr::Kind::kNone ? nullptr : N_("HDR is off."); };
    const auto shadows = [] { return xsgcfg::GetInt("renderer.shadows") > 0 ? nullptr : N_("Dynamic shadows are off."); };
    const auto mouse = [] { return xsgcfg::GetBool("mouse.enabled") ? nullptr : N_("Mouse input is off."); };
    const auto sound = [] { return xsgcfg::GetBool("audio.enabled") ? nullptr : N_("Audio is off."); };
    const auto uncut = [] { return xsgcfg::GetBool("game.uncensored") ? nullptr : N_("The uncensored scene is off."); };
    const auto original_ui = [] { return !xsgcfg::ModernUi(); };
    const auto walk = [mouse] { return xsgcfg::Get("game.camera") == "free" ? N_("The third-person camera uses the mouse to look around.") : mouse(); };
    const auto fixed = [] { return xsgcfg::Get("game.camera") == "free" ? nullptr : N_("Only used by the third-person camera."); };
    const auto nomap = [] { return xsgcfg::GetBool("display.minimap") ? nullptr : N_("The minimap is off."); };
    const auto nophoto = [] {
        return xsgdraw::Engine() ? nullptr : N_("Photo mode needs the PC graphics engine.");
    };
    std::vector<Section> s;

    // ---- Display
    Row shape = Choice("", N_("Aspect ratio"), N_("How wide scenes are shown. They were staged for 4:3, so a wider view shows more at the sides, now and then "
                       "a character waiting for a cue."),
                       {{"auto", N_("Auto"), N_("Fills your display, ultrawide included.")},
                        {"wide", N_("16:9"), N_("Black bars at the sides on an ultrawide display.")},
                        {"4:3", N_("4:3"), N_("The original framing.")},
                        {"stretch", N_("Stretched"), N_("The 4:3 image stretched to the edges.")}});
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
    Row tv = Choice("display.crt", N_("CRT filter"), N_("Makes the image look like it does on a tube television."),
                    {{"off", N_("Off"), ""}, {"scanlines", N_("Scanlines"), N_("Only the dark gaps between lines.")},
                     {"consumer", N_("Consumer TV"), N_("Soft, with a slot mask and a curved screen.")},
                     {"trinitron", N_("Trinitron"), N_("Vertical stripes, sharper.")}, {"pvm", N_("Studio monitor"), N_("Crisp lines and a fine grille.")},
                     {"shadow", N_("Shadow mask"), N_("A dot pattern with the strongest glow.")}});
    tv.set = [](const std::string& v) {
        xsgcfg::Set("display.crt", v);
        for (const char* k : {"scanlines", "mask", "halation", "bloom", "curvature"})   // each filter has its own tuning
            xsgcfg::Set((std::string("display.crt_") + k).c_str(), "-1");
    };
    Row monitor = Choice("display.monitor", N_("Monitor"), xsgmonitor::Wayland()
                             ? N_("The display the game opens on. On Wayland the desktop places windows, so the game goes there in fullscreen.")
                             : N_("The display the game opens on."), {});
    monitor.list = [] {
        static std::set<std::string> names;     // (the labels point into it)
        std::vector<Opt> o = {{"last", N_("The one it was on"), N_("Where it was when you closed it.")}};
        for (const std::string& n : xsgmonitor::Names()) o.push_back({n, names.insert(n).first->c_str(), ""});
        return o;
    };
    monitor.If([] { return xsgmonitor::Names().size() > 1 || xsgcfg::Get("display.monitor") != "last"; });
    s.push_back({N_("Display"), ic::kMonitor, {
        Choice("display.fullscreen", N_("Display mode"), kFullscreenKeys,
               {{"1", N_("Borderless fullscreen"), ""}, {"0", N_("Windowed"), ""}}),
        monitor,
        Choice("display.window_scale", N_("Window size"), N_("You can also drag the window's edges."),
               {{"1", N_("480p"), ""}, {"2", N_("720p"), ""}, {"3", N_("900p"), ""}, {"4", N_("1080p"), ""}, {"5", N_("1440p"), ""}})
            .Off([] { return xsgcfg::GetBool("display.fullscreen") ? N_("Only used in windowed mode.") : nullptr; }),
        Choice("game.unfocused", N_("When in background"), N_("What the game does while another window is active."),
               {{"pause", N_("Pause"), ""}, {"mute", N_("Keep running, muted"), ""}, {"run", N_("Keep running"), ""}}),
        shape,
        Choice("display.cutscene_shape", N_("Cutscene shape"), N_("The shape of cutscenes, with black bars at the sides. Battles, the field and menus keep the "
               "aspect ratio above."),
               {{"game", N_("Same as the game"), ""}, {"4:3", N_("4:3"), N_("As the scenes were staged.")}, {"16:10", N_("16:10"), ""}, {"16:9", N_("16:9"), ""},
                {"21:9", N_("21:9"), ""}}).If(xsgdraw::Engine)
            .Off([] { return xsgshape::WideW() <= 512 ? N_("Only used when the aspect ratio is wider than 4:3.") : nullptr; }).Adv(),
        Choice("display.frame_rate", N_("Frame rate"), N_("Draws additional frames between the game's own for smoother motion. The speed of the game does not change."),
               {{"original", N_("Original"), N_("30 or 60 frames per second, as the game draws them. The least input lag.")},
                {"60", N_("60 FPS"), ""}, {"120", N_("120 FPS"), ""}, {"144", N_("144 FPS"), ""}, {"165", N_("165 FPS"), ""}, {"240", N_("240 FPS"), ""},
                {"display", N_("Match display"), N_("The refresh rate of your display.")},
                {"unlimited", N_("Unlimited"), N_("As many as your PC can draw. Uses the most power.")}}).If(xsgdraw::Engine),
        Choice("display.present", N_("V-Sync"), N_("Waits for your display before showing a new picture, so that it never tears into strips when the camera "
               "moves. The game itself always runs at 60 steps per second."),
               {{"mailbox", N_("On, low lag"), N_("No tearing, and always the newest picture, so the controls feel quick. The best choice for almost every display.")},
                {"fifo", N_("On"), N_("No tearing. Each picture waits its turn, which adds a little lag. Choose it if \"On, low lag\" stutters. "
                               "A display below 60 Hz slows the game down.")},
                {"auto", N_("Adaptive"), N_("Like On, but a late picture is shown at once: a moment of tearing instead of a stutter.")},
                {"immediate", N_("Off"), N_("The least lag, but the picture tears when the camera moves.")}}),
        Toggle("display.hdr", N_("HDR"), N_("Uses the brightness of your HDR display: with the PC graphics engine, lamps, spells and the sun shine brighter than white. "
               "Text and menus stay at paper white.")).Off([] { return eg::hdr::Why(); }).If(hdr_screen),
        Choice("display.hdr_white", N_("Paper white"), N_("How bright white is, in the picture and in the menus."),
               {{"auto", N_("Auto"), N_("As bright as your desktop.")}, {"100", N_("100 nits"), ""}, {"140", N_("140 nits"), ""}, {"200", N_("200 nits"), ""}, {"250", N_("250 nits"), ""},
                {"300", N_("300 nits"), ""}, {"400", N_("400 nits"), ""}, {"500", N_("500 nits"), ""}}).Off(hdr_on).If(hdr_screen),
        Choice("display.hdr_peak", N_("Peak brightness"), N_("How bright the brightest highlights may be."),
               {{"auto", N_("Auto"), N_("What your display reports.")}, {"400", N_("400 nits"), ""}, {"600", N_("600 nits"), ""}, {"800", N_("800 nits"), ""}, {"1000", N_("1000 nits"), ""},
                {"1500", N_("1500 nits"), ""}, {"2000", N_("2000 nits"), ""}, {"4000", N_("4000 nits"), ""}}).Off(hdr_on).If(hdr_screen),
        Choice("display.hdr_format", N_("HDR signal"), N_("How the image goes to your display."),
               {{"auto", N_("Auto"), ""}, {"scrgb", N_("scRGB"), N_("16-bit floating point, as Windows composes the desktop.")}, {"hdr10", N_("HDR10"), N_("10 bits, as HDR video.")}})
            .Off(hdr_on).If(hdr_screen).Adv(),
        Head(N_("Image filter")),
        tv,
        Slide("display.crt_strength", N_("Filter strength"), N_("How strongly the filter is applied."), 0, 100, 5, N_("%d%%")).Off(crt),
        Toggle("display.crt_interlace", N_("Blend TV lines"), N_("Mixes each pair of lines as an old television does, so thin striped letters and fences look "
               "solid instead of flickering. Off: the sharpest lines.")).Off(crt).Adv(),
        Slide("display.crt_scanlines", N_("Scanline intensity"), N_("How dark the gaps between lines are."), -1, 100, 1, N_("%d%%"), NC_("slider minimum", "Auto")).Off(crt).Adv(),
        Slide("display.crt_mask", N_("Mask intensity"), N_("How visible the stripe or dot pattern is."), -1, 100, 1, N_("%d%%"), NC_("slider minimum", "Auto")).Off(crt).Adv(),
        Slide("display.crt_halation", N_("Halation"), N_("The wide glow of light scattered in the glass."), -1, 100, 1, N_("%d%%"), NC_("slider minimum", "Auto")).Off(crt).Adv(),
        Slide("display.crt_bloom", N_("Bloom"), N_("How far bright areas spread."), -1, 100, 1, N_("%d%%"), NC_("slider minimum", "Auto")).Off(crt).Adv(),
        Slide("display.crt_curvature", N_("Screen curvature"), N_("How much the screen bulges."), -1, 100, 1, N_("%d%%"), NC_("slider minimum", "Auto")).Off(crt).Adv(),
    }});

    // ---- Graphics
    Row look = Choice("", N_("Graphics preset"), N_("Sets the options below in one step."), {std::begin(kLookRows), std::end(kLookRows)});
    look.get = LookNow;
    look.set = [](const std::string& v) { ApplyLook(v.c_str()); };
    const auto next = [] { return xsgdraw::Engine(); };
    Row engine = Choice("renderer.engine", N_("Graphics engine"), N_("What draws the game. You can switch while you play."),
                        {{"new", N_("PC"), N_("Drawn by your graphics card at your display's resolution, in widescreen, with the options below. The best choice.")},
                         {"ps2", N_("Original (PS2)"), N_("Draws exactly what the console drew, 512 x 448 in 4:3, without the options below. Choose it to see "
                                                   "the game as it was, or if something looks wrong with PC.")}});
    engine.set = [](const std::string& v) {
        xsgcfg::Set("renderer.engine", v);
    };
    engine.Off(eg::card::Why);
    s.push_back({N_("Graphics"), ic::kImage, {
        look,
        Head(N_("Quality")),
        engine,
        Choice("renderer.resolution", N_("Resolution"), N_("How finely the 3D scene is drawn. Text and menus are always sharp."),
               {{"auto", N_("Automatic"), N_("As fine as your graphics card has time and memory for, up to 200%.")}, {"50", N_("50%"), ""}, {"67", N_("67%"), ""}, {"75", N_("75%"), ""},
                {"100", N_("100%"), N_("Your display's resolution.")}, {"141", N_("141%"), ""}, {"200", N_("200%"), N_("The cleanest edges.")},
                {"exact", N_("As on the PS2"), N_("The console's lines, multiplied.")}}).If(next)
            .Off([] { return eg::picture::Exact() && xsgcfg::Get("renderer.resolution") != "exact" ? N_("This graphics card draws the scene only at the PS2's lines.") : nullptr; }),
        Choice("renderer.antialiasing", N_("Edge smoothing"), N_("Smooths jagged edges. Fast and Fine work at a resolution of 100% or less, where they are needed."),
               {{"0", N_("Off"), ""}, {"1", N_("Fast"), N_("Costs almost nothing.")}, {"2", N_("Fine"), N_("Smoother lines and steps, for a little more.")}, {"3", N_("Temporal"), N_("Also calms thin lines and hair that shimmer as you move, at any resolution. Slightly softer.")}}).If(next),
        Choice("renderer.textures", N_("Textures"), N_("Sharper textures are made on this PC in the background and kept. A new place shows the original until they are ready."),
               {{"original", N_("Original"), ""}, {"enhanced", NC_("textures", "Enhanced"), "", "textures"}}).If(next),
        Info(N_("Kept textures"), N_("The sharper textures kept on this PC. Past the limit the ones longest unused go; [renderer] texture_cache in the settings file sets it, in MB."),
             [] { return TS("%.1f GB of at most %.1f GB", double(eg::surface::CacheBytes()) / (1 << 30), double(eg::surface::Cap()) / (1 << 30)); })
            .If([] { return xsgdraw::Engine() && eg::surface::CacheBytes() > 0; }).Adv(),
        Choice("renderer.texture_filter", N_("Texture filtering"), N_("Smooth keeps floors and walls in the distance calm."),
               {{"original", N_("Original"), N_("Samples them as the PS2 does.")}, {"smooth", N_("Smooth"), ""}}).If(next),
        Toggle("renderer.texture_dump", N_("Write out textures"), N_("For texture packs: each texture is written once, when it is first seen, into the folder textures_written beside mods.")).If(next).Adv(),
        Slide("renderer.shadows", N_("Dynamic shadows"), N_("Characters cast real shadows on floors and walls instead of the original round blobs."), 0, 100, 5,
              N_("%d%%"), NC_("slider minimum", "Off")).Cost(N_("Uses some GPU power in busy scenes.")).If(xsgdraw::Engine),
        Slide("renderer.ao", N_("Ambient occlusion"), N_("Soft shading in corners, under furniture and at feet."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.glow", N_("Glow"), N_("Lamps, screens and other bright things shine a little past their edges."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.bounce_light", N_("Bounce light"), N_("Light from lit floors and walls falls softly on the characters near them."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.rim_light", N_("Rim light"), N_("A soft edge of light round the characters, in the colors of the place they stand in."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.sharpen", N_("Sharpening"), N_("Makes the 3D picture crisper after it is enlarged to your display. Text and menus are not touched."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.surface_detail", N_("Surface detail"), N_("Seams and grooves in walls, consoles and clothes stand out a little, as relief under the light."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.relief", N_("Wall and floor relief"), N_("Tiles, seams and panels have real depth: they shift against each other as the camera moves."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.character_light", N_("Character lighting"), N_("Characters are lit from where the light of the room comes from, and throw shadows on themselves and each other."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).Off(shadows).If(next),
        Slide("renderer.character_shine", N_("Material shine"), N_("Hair, metal and leather of the characters shine in the light, each in its own way."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).Off(shadows).If(next),
        Slide("renderer.effect_light", N_("Light from effects"), N_("Spells, shots and explosions light up the floor, the walls and the people around them."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.light_beams", N_("Light beams and dust"), N_("The air under bright lamps glows softly, and dust drifts through it."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Toggle("renderer.character_shading", N_("Character shading"), N_("Hair, skin, cloth and eyes of character models from mods are lit as such. The game's own models stay as they are.")).If(next),
        Slide("renderer.haze", N_("Distance haze"), N_("What lies far in a room fades a little into the air, so the picture reads in depth."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.reflections", N_("Floor reflections"), N_("Shiny floors mirror what stands on them, as far as the picture shows it."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.depth_of_field", N_("Depth of field"), N_("In cutscene close-ups, what lies far from the character in focus is softly blurred, as a camera lens would."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.distance_blur", N_("Background blur"), N_("While you play, what lies far behind your character is slightly out of focus."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Slide("renderer.color_grade", N_("Color grading"), N_("A gentle film look: a soft contrast curve, livelier color, warmer lights and cooler shadows. Changes the original colors; text and menus are not touched."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Off")).If(next),
        Toggle("renderer.soft_particles", N_("Soft effects"), N_("Spell and fire effects fade out where they meet the floor, instead of ending in a straight line."))
            .Cost(N_("With shadows and ambient occlusion off, it makes drawing slower on a weak graphics chip.")).If(next),
        Choice("renderer.sky", N_("Sky"), N_("Clouds, stars and the views in the distance."),
               {{"original", N_("Original"), N_("The PS2's own pictures, without their gaps and seams.")},
                {"enhanced", NC_("sky", "Enhanced"), N_("Drifting clouds and sharp stars at your resolution, in the original's colors."), "sky"}}).If(xsgdraw::Engine),
        Head(N_("Scaling")).If(lines),
        Choice("display.filter", N_("Upscaling"), N_("How the picture, drawn at the PS2's lines, is enlarged to your display."),
               {{"linear", N_("Bilinear"), N_("Smooth.")}, {"nearest", N_("Nearest neighbor"), N_("Sharp pixels.")}}).If(lines),
        Choice("display.scale_mode", N_("Integer scaling"), N_("Scales by whole numbers only: every pixel has the same size, with bars around the image."),
               {{"fit", N_("Off"), ""}, {"integer", N_("On"), ""}}).If(lines).Adv(),
        Head(N_("Original (PS2) engine")).If(chip),
        Choice("renderer.ssaa", N_("Anti-aliasing"), N_("Supersampling (SSAA): several samples for every pixel, for smoother edges."),
               {{"1", N_("Off"), ""}, {"2", N_("SSAA 2x"), ""}, {"4", N_("SSAA 4x"), ""}, {"8", N_("SSAA 8x"), ""}, {"16", N_("SSAA 16x"), ""}})
            .Cost(N_("Each step doubles the video memory the chip uses.")).If(chip).Adv(),
        Toggle("renderer.ssaa_textures", N_("Texture supersampling"), N_("Samples textures as finely as edges."))
            .Off([] { return xsgcfg::GetInt("renderer.ssaa") < 2 ? N_("Requires anti-aliasing.") : nullptr; }).If(chip).Adv(),
        Toggle("renderer.hires_scanout", N_("High-res output"), N_("Uses the extra samples for a higher resolution instead of smoother edges."))
            .Off([] { return xsgcfg::GetInt("renderer.ssaa") < 4 ? N_("Requires SSAA 4x or higher.") : nullptr; }).If(chip).Adv(),
        Head(N_("Hardware")),
        Info(N_("Graphics card"), N_("To use another one, set [renderer] gpu in the settings file."), xsgmenu::GpuName),
        Toggle("renderer.vulkan_overlays", N_("Third-party overlays"), N_("Lets Steam, OBS, RivaTuner and similar tools hook into the game. Turn it on if one of them "
               "does not see the game.")).Cost(N_("Makes drawing a little slower.")).Adv(),
    }});

    // ---- Audio
    s.push_back({N_("Audio"), ic::kSpeakerHigh, {
        Toggle("audio.enabled", N_("Audio"), N_("Turns all sound on or off.")),
        Choice("audio.device", N_("Output device"), N_("Where the sound plays. If it is unplugged, the system default plays until it is back."), {}).Off(sound),
        Slide("audio.master", N_("Master volume"), "", 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Muted")).Off(sound),
        Slide("audio.music", N_("Music volume"), "", 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Muted")).Off(sound),
        Slide("audio.effects", N_("Effects volume"), N_("Footsteps, doors, weapons and menus."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Muted")).Off(sound),
        Slide("audio.voice", N_("Voice volume"), N_("Voices in cutscenes. A cutscene's music is mixed into the same recording, so it follows this volume."),
              0, 100, 5, N_("%d%%"), NC_("slider minimum", "Muted")).Off(sound),
        Slide("audio.movie", N_("Movie volume"), N_("The sound of the movies."), 0, 100, 5, N_("%d%%"), NC_("slider minimum", "Muted")).Off(sound),
        GameOption(PM_OPT_SOUND, N_("Audio output"), N_("Stereo, or mono for a single speaker. Stored in your save.")),
        Choice("audio.latency", N_("Audio latency"), N_("How far ahead the sound is prepared."),
               {{"low", N_("Low"), N_("About 25 ms. Sound closest to the picture, for a fast PC.")}, {"normal", N_("Normal"), N_("About 50 ms.")},
                {"high", N_("High"), N_("About 100 ms. If the sound crackles or drops out.")}}).Off(sound).Adv(),
        Toggle("audio.sound_driver", N_("Sound engine"), N_("The console's own sound program, which plays all music, effects and voices. Off is for testing only: "
               "the game is silent without it.")).Adv(),
    }});

    // ---- Gameplay: what most change first, the finer rows behind its Advanced settings
    s.push_back({N_("Gameplay"), ic::kSlidersHorizontal, {
        Choice("game.difficulty", N_("Difficulty"), N_("Changes the damage dealt and taken in fights, the experience, points and money they bring, and how fast "
               "the Boost gauge fills. Enemies keep their HP, so story fights go as written. You can change it at any time."),
               {{"story", N_("Story"), N_("Twice the damage dealt, 40% taken, 50% more rewards, Boost twice as fast. Achievements pause.")},
                {"easy", N_("Easy"), N_("40% more damage dealt, 70% taken, 25% more rewards, Boost 50% faster. Achievements pause.")},
                {"original", N_("Original"), N_("The game's own numbers.")},
                {"hard", N_("Hard"), N_("80% damage dealt, 140% taken, Boost 25% slower.")},
                {"expert", N_("Expert"), N_("60% damage dealt, 180% taken, Boost at half speed.")}}),
        Choice("game.battle_speed", N_("Battle speed"), N_("Speeds up attacks, Ether and enemy turns. Menus and texts keep their pace."),
               {{"normal", N_("Normal"), N_("The original speed.")}, {"fast", N_("Fast"), N_("Up to twice as fast.")}, {"fastest", N_("Fastest"), N_("Up to three times as fast.")}}),
        Toggle("game.auto_battle", N_("Auto battle button"), N_("In fights, L3 (the left stick's click, or its key) or a click on the button lets the party fight by "
               "itself: it heals and revives, boards an A.G.W.S. against a tough enemy, hits weaknesses it knows and otherwise "
               "attacks. Any other button takes over again.")),
        Choice("game.auto_battle_items", N_("Auto battle items"), N_("What the auto battle may take from the bag."),
               {{"basic", N_("Basic"), N_("The ones the shops sell: Med Kits up to DX, Ether Packs up to S, Revive.")},
                {"all", N_("All"), N_("Any item that heals, revives or gives back EP, the smallest that does the job.")}})
            .Off([] { return xsgcfg::GetBool("game.auto_battle") ? nullptr : N_("Auto battle button is off."); }).Adv(),
        Head(N_("Text")),
        Choice("game.text_speed", N_("Text speed"), N_("How fast dialogue appears. Subtitles always appear at once."),
               {{"normal", N_("Normal"), N_("The original speed.")}, {"fast", N_("Fast"), N_("Three times as fast.")}, {"instant", N_("Instant"), ""}}),
        Slide("display.text_size", N_("Text size"), N_("The size of what people say, of the subtitles in cutscenes and movies, and of the menus' and the fights' text as far as there is room. Long lines wrap."),
              80, 150, 10, N_("%d%%")).If([] { return xsgcfg::ModernUi(); }),
        Toggle("display.subtitle_backing", N_("Subtitle background"), N_("A dark band behind subtitles, so they stay readable on bright scenes."))
            .If([] { return xsgcfg::ModernUi(); }),
        Toggle("game.text_auto", N_("Auto-advance text"), N_("Turns the page after the time it takes to read it. A line in the box shows how long it stays. \xee\x80\x86 switches this during dialogue.")),
        Choice("game.text_auto_speed", N_("Auto-advance speed"), N_("How long a page stays, depending on how much there is to read."),
               {{"slow", N_("Slow"), ""}, {"normal", N_("Normal"), ""}, {"fast", N_("Fast"), ""}})
            .Off([] { return xsgcfg::GetBool("game.text_auto") ? nullptr : N_("Auto-advance text is off."); }),
        Head(N_("Camera")),
        Choice("game.camera", N_("Camera mode"), N_("How you see the world while you explore. Cutscenes and battles keep their own cameras."),
               {{"fixed", N_("Original"), N_("The fixed camera angles of each area.")},
                {"free", N_("Third person"), N_("Follows your character. Turn it with the mouse, the right stick or the arrow keys, zoom with the mouse wheel.")}}),
        Slide("game.camera_distance", N_("Camera distance"), N_("How far behind your character the camera stays. The mouse wheel changes it too."), 10, 80, 2, N_("%d%%")).Of(32).Off(fixed).Adv(),
        Slide("game.camera_fov", N_("Field of view"), N_("Vertical, for the third-person camera."), 35, 80, 5, N_("%d\xc2\xb0")).Off(fixed).Adv(),
        Slide("game.camera_speed", N_("Stick sensitivity"), N_("How fast the right stick turns the camera."), 20, 300, 10, N_("%d%%")).Off(fixed),
        Slide("game.camera_mouse", N_("Mouse sensitivity"), N_("How fast the mouse turns the camera."), 20, 300, 10, N_("%d%%")).Off(fixed),
        Toggle("game.camera_invert", N_("Invert camera Y-axis"), "").Off(fixed),
        Choice("game.camera_curve", N_("Stick response"), N_("How the right stick's push becomes turning speed."),
               {{"linear", N_("Linear"), N_("As far as you push, as fast it turns.")}, {"standard", N_("Standard"), N_("Slower near the middle, for small corrections.")},
                {"precise", N_("Precise"), N_("Slower still near the middle; full speed only at the edge.")}}).Off(fixed).Adv(),
        Toggle("game.camera_follow", N_("Auto-rotate camera"), N_("Swings behind your character while you run, unless you turn it yourself.")).Off(fixed).Adv(),
        Choice("game.camera_center_button", N_("Center camera button"), N_("Turns the camera behind your character. On the keyboard: the key bound to R3 (3)."),
               {{"none", N_("None"), ""}, {"r3", N_("Right stick click"), N_("If it is photo mode's button too, photo mode opens with its key or from the pause screen.")},
                {"l3", N_("Left stick click"), N_("Unless the large map, the goal or fast-forward has it.")}}).Off(fixed).Adv(),
        Toggle("game.camera_invert_x", N_("Invert camera X-axis"), "").Off(fixed).Adv(),
        Head(N_("Fast-forward")),
        Choice("game.turbo_speed", N_("Fast-forward speed"), N_("How fast the game runs while you fast-forward."),
               {{"2", N_("2x"), ""}, {"3", N_("3x"), ""}, {"4", N_("4x"), ""}, {"8", N_("8x"), ""}, {"uncapped", N_("Unlimited"), ""}}),
        Choice("game.turbo_sound", N_("Fast-forward sound"), N_("What of the sound speeds up with the picture. It keeps its pitch."),
               {{"cutscenes", N_("Cutscenes"), N_("Voices and the scene's sound keep up with the picture, so lines stay whole. At 8x and more only snatches are heard.")},
                {"always", N_("Always"), N_("Music and effects speed up too.")},
                {"never", N_("Never"), N_("All sound keeps its pace, so a line can be cut short.")}}),
        Choice("game.turbo_toggle", N_("Fast-forward mode"), "",
               {{"0", N_("Hold"), N_("Runs while you hold it.")}, {"1", N_("Toggle"), N_("One press starts it, another one stops it.")}}),
        Head(N_("Cutscenes")),
        Toggle("game.movies", N_("Movies"), N_("The pre-rendered movies between chapters. Off skips them.")),
        Toggle("game.uncensored", N_("Uncensored scene"), N_("Plays movie 3039C in the uncensored version of the Japanese release, with English voices. Needs that version's file, "
               "3039C_un.pss, in the folder for uncensored files.")),
        Toggle("game.uncensored_subs", N_("Uncensored scene subtitles"), N_("English subtitles at the top. The Japanese ones are part of the movie.")).Off(uncut).Adv(),
        PathRow("game.uncensored_dir", N_("Uncensored files"), N_("The folder with the uncensored movie. Default: \"uncensored\" next to the game."), FileAsk::kFolder).Off(uncut).Adv(),
        Head(N_("Saves")),
        Toggle("game.autosave", N_("Autosave"), N_("Saves when you enter a room, at most once a minute.")).If([] { return xsgcfg::ModernUi(); }),
        Toggle("game.autosave_scenes", N_("Autosave at scenes"), N_("Also saves as each cutscene starts."))
            .If([] { return xsgcfg::ModernUi(); }),
        Toggle("game.save_anywhere", N_("Save anywhere"), N_("Lets you save from the menu wherever it is safe. Off: only at save points, like on the PS2."))
            .If([] { return xsgcfg::ModernUi(); }),
        Slide("game.autosave_keep", N_("Autosave slots"), N_("A new autosave replaces the oldest one. Your own saves are never touched."), 1, 20, 1, N_("%d"))
            .Off([] { return xsgcfg::GetBool("game.autosave") ? nullptr : N_("Autosave is off."); }).If([] { return xsgcfg::ModernUi(); }).Adv(),
        PathRow("game.save_dir", N_("Save folder"), N_("Where your saves are kept. Saves already in the old folder stay there."), FileAsk::kFolder)
            .If([] { return xsgcfg::ModernUi(); }).Adv(),
        Toggle("game.memcard", N_("Memory card"), N_("A memory card in slot 1 for the classic interface.")).If(original_ui),
        PathRow("game.memcard_dir", N_("Memory card folder"), N_("Where that card's saves are stored."), FileAsk::kFolder).If(original_ui),
        Head(N_("Compatibility")),
        Choice("game.fps_limit", N_("Game speed"), N_("How fast the game itself runs: everything except audio. For smoother motion at normal speed use Display, Frame rate."),
               {{"60", N_("Normal"), ""}, {"30", N_("Half"), ""}, {"120", N_("Double"), ""}, {"uncapped", N_("As fast as possible"), N_("Far too fast to play.")}}).Adv(),
        Toggle("game.modified_disc", N_("Allow modified discs"), N_("Accepts a copy of the disc that differs from the US release, such as a fan translation, as long as its game files keep their size.")).Adv(),
    }});

    // ---- Interface: what is drawn over the game, and its helpers
    Row language = Choice("display.language", N_("Language"), N_("The language of the menus, messages and the battle display. What people say stays as on the disc."), {});
    language.list = [] {   // the files there are (xsg_lang.h); each language by its own name
        static std::vector<XsgLang> langs(64);
        static std::string sys_help, cur_help;
        const int n = std::min(xsg_lang_list(langs.data(), int(langs.size())), int(langs.size()));
        char sys[16];
        xsg_lang_system(sys, sizeof sys);
        const char* sys_name = n ? langs[0].name : "English";   // (English is first)
        for (int i = 0; i < n; ++i)
            if (!std::strcmp(langs[size_t(i)].code, sys)) sys_name = langs[size_t(i)].name;
        sys_help = TS("%s, the system's language, or English when there is no file for it.", sys_name);
        const std::string missing = LangMissing();
        cur_help = missing.empty() ? std::string() : TS("The fonts have no %s and other letters of it: a mod's fonts/ can bring them.", missing.c_str());
        std::vector<Opt> o = {{"auto", N_("Same as the system"), sys_help.c_str()}};
        for (int i = 0; i < n; ++i)
            o.push_back({langs[size_t(i)].code, langs[size_t(i)].name, langs[size_t(i)].code == std::string(xsg_lang_code()) ? cur_help.c_str() : ""});
        return o;
    };
    s.push_back({N_("Interface"), ic::kListBullets, {
        language,
        Choice("display.ui", N_("Interface style"), N_("Menus, dialogue, shops, saves and the battle display."),
               {{"modern", N_("Modern"), N_("Sharp at any resolution, made for keyboard, mouse and controller.")},
                {"original", N_("Classic"), N_("The original PS2 interface. Saves go to memory cards.")}}),
        Slide("display.hud_inset", N_("HUD position"), N_("Moves health, turn order, minimap, goal and button prompts from the sides toward the center, so your eyes travel less on an ultrawide display. "
              "The image and the menus stay as they are."), 0, 100, 5, N_("%d%% in"), NC_("slider minimum", "Screen edges")).If([] { return xsgcfg::ModernUi(); }).Adv(),
        Toggle("display.ui_motion", N_("Interface animations"), N_("Turn this off if moving menus bother you.")).If([] { return xsgcfg::ModernUi(); }),
        Choice("overlay.mode", N_("Performance overlay"), N_("Shown in the corner of the screen. F10 switches it at any time."),
               {{"off", N_("Off"), ""}, {"fps", N_("FPS"), ""}, {"full", N_("Detailed"), ""}}),
        Toggle("display.inspector", N_("Inspector"), N_("For modders and testers: its key (`, or as set in Controls) shows the room, its people, the scripts that run, the sounds and "
               "the files read, and which of them a mod replaced. The game goes on; nothing in it changes.")).Adv(),
        Head(N_("Hints")),
        Toggle("game.hints", N_("Control hints"), N_("A short hint at the foot of the screen the first time a control is of use: moving, talking, the menu, the map, "
               "pause, the free camera and choosing a target in a fight. Each one goes for good once you have done what it says."))
            .If([] { return xsgcfg::ModernUi(); }),
        Act(N_("Show the hints again"), N_("Every control hint comes once more, as for a new player."), [] {
            HintsAgain();
            Toast(_("The control hints will show again."), false);
        }).Off([] { return xsgcfg::GetBool("game.hints") ? nullptr : N_("Control hints are off."); }).If([] { return xsgcfg::ModernUi(); }),
        Toggle("game.progress_hints", N_("Exploration hints"), N_("Says when an area still has something to find. The Progress page lists what.")),
        Head(N_("Quick heal")),
        Choice("game.quick_heal", N_("Quick heal"), N_("One press heals the party while you explore, without opening the menu (Controls, Port controls has the key). It heals everybody under 90% HP and says what it used."),
               {{"ethers", N_("Ethers, then items"), N_("Healing Ethers while there is EP, then healing items.")}, {"items", N_("Items only"), N_("Keeps your EP.")},
                {"off", N_("Off"), ""}}).If([] { return xsgcfg::ModernUi(); }),
        Head(N_("Goal and log")),
        Choice("game.log_goal", N_("Goal on screen"), N_("The story's current goal, top left, while you explore. Its key (Controls, Port controls) shows it at any time."),
               {{"change", N_("When it changes"), N_("For a few seconds when it changes and after loading.")}, {"always", N_("Always"), N_("Small, all the time.")},
                {"off", N_("Off"), N_("Only when you press its key.")}}),
        Toggle("game.log_warnings", N_("Missable warnings"), N_("Shortly before the story leaves places behind for good, says how many things there you have not found.")),
        Toggle("game.log_sides", N_("Side goals"), N_("The Log lists Segment Addresses, emails, errands, optional fights and minigame prizes, and a note says when one begins or ends.")),
        Head(N_("Map")),
        Toggle("display.minimap", N_("Minimap"), N_("The room's map in a corner while you explore. The large map has a key of its own (Controls, Port controls).")),
        Choice("display.minimap_size", N_("Minimap size"), "", {{"small", N_("Small"), ""}, {"medium", N_("Medium"), ""}, {"large", N_("Large"), ""}}).Off(nomap),
        GameOption(PM_OPT_RADAR, N_("Radar"), N_("The game's radar: people and enemies near you, on the minimap or in its own disc. Stored in your save.")),
        Toggle("display.minimap_chests", N_("Show containers"), N_("Chests and boxes on the maps, opened or not, and on a room's card what is still to find there. A spoiler for the explorer.")),
        Choice("display.minimap_turn", N_("Minimap orientation"), "",
               {{"camera", N_("With the camera"), N_("Up is where the camera looks.")}, {"north", N_("North up"), N_("The room keeps its direction.")}}).Off(nomap).Adv(),
        Choice("display.minimap_corner", N_("Minimap position"), "",
               {{"top_left", N_("Top left"), ""}, {"top_right", N_("Top right"), ""}, {"bottom_left", N_("Bottom left"), ""}, {"bottom_right", N_("Bottom right"), ""}}).Off(nomap).Adv(),
        Slide("display.minimap_opacity", N_("Minimap opacity"), "", 30, 100, 5, N_("%d%%")).Off(nomap).Adv(),
        Toggle("display.map_doors", N_("Show doors"), N_("Doors and exits on the maps. A shut one has a lock, and a clock or a hexagon when the story or a Segment Address keeps it shut.")).Adv(),
        Toggle("display.map_ladders", N_("Show ladders and lifts"), N_("Where a ladder or a lift takes you to another room, on the maps.")).Adv(),
        Toggle("display.map_saves", N_("Show save points"), N_("Save points on the maps.")).Adv(),
        Toggle("display.map_shops", N_("Show shops"), N_("Shops on the maps.")).Adv(),
        Toggle("display.map_machines", N_("Show EVS points"), N_("EVS points, where the simulator starts, and the way back out of it, on the maps.")).Adv(),
    }});

    // ---- Controls
    Row device = Choice("", N_("Controller in use"), N_("Which controller plays when several are connected."), {});
    device.kind = Row::kAct, device.get = DeviceName, device.act = DeviceMenu;
    device.Adv();
    Row setup = Choice("", N_("Set up a controller"), N_("For a controller the game does not know, or one whose buttons come out wrong: "
                       "press each of its buttons in turn."), {});
    setup.kind = Row::kAct, setup.get = PadSetupName, setup.act = PadSetupMenu;
    Row profile = Choice("", N_("Control profile"), N_("Named sets of bindings and controller settings: make one for each game style or controller, "
                         "and switch between them here or with a button while you play."), {});
    profile.kind = Row::kAct, profile.get = [] { return ProfileShown(); }, profile.act = ProfileMenu;
    s.push_back({N_("Controls"), ic::kGameController, {
        Head(N_("Controller")),
        Choice("gamepad.confirm", N_("Confirm button"), N_("The PS2 version confirms with the right button and cancels with the bottom one."),
               {{"pc", N_("Bottom"), N_("A on an Xbox controller, Cross on a PlayStation one. On Nintendo controllers it is A, on the right.")},
                {"ps2", N_("Right"), N_("Like on the PS2: B on an Xbox controller, Circle on a PlayStation one.")}}),
        Slide("gamepad.rumble", N_("Vibration"), N_("How strongly the controller vibrates."), 0, 100, 10, N_("%d%%"), NC_("slider minimum", "Off")),
        Slide("gamepad.deadzone", N_("Left stick deadzone"), N_("Raise this if a character moves without you touching the stick."),
              0, 16000, 500, N_("%d%%")).Of(32767),
        Slide("gamepad.deadzone_right", N_("Right stick deadzone"), N_("Raise this if the camera turns without you touching the stick."),
              0, 16000, 500, N_("%d%%")).Of(32767),
        Slide("gamepad.sensitivity_left", N_("Left stick sensitivity"), N_("Above 100%, a small push already counts as a full one."), 50, 200, 10, N_("%d%%")).Adv(),
        Slide("gamepad.sensitivity_right", N_("Right stick sensitivity"), N_("Above 100%, a small push already counts as a full one."), 50, 200, 10, N_("%d%%")).Adv(),
        Toggle("gamepad.invert_lx", N_("Invert left stick X-axis"), "").Adv(),
        Toggle("gamepad.invert_ly", N_("Invert left stick Y-axis"), "").Adv(),
        Toggle("gamepad.invert_rx", N_("Invert right stick X-axis"), N_("For the camera, Gameplay, Camera has its own.")).Adv(),
        Toggle("gamepad.invert_ry", N_("Invert right stick Y-axis"), N_("For the camera, Gameplay, Camera has its own.")).Adv(),
        Toggle("gamepad.swap_sticks", N_("Swap sticks"), N_("The right stick moves, the left one turns the camera.")).Adv(),
        Slide("gamepad.trigger_threshold", N_("Left trigger deadzone"), N_("How far a trigger has to be pressed before it counts."), 0, 32000, 1000, N_("%d%%")).Of(32767).Adv(),
        Slide("gamepad.trigger_threshold_right", N_("Right trigger deadzone"), N_("How far a trigger has to be pressed before it counts."), 0, 32000, 1000, N_("%d%%")).Of(32767).Adv(),
        Choice("gamepad.layout", N_("Controller type"), N_("The kind of controller you play with. It names the buttons, and on a Nintendo controller A, on the right, confirms."),
               {{"auto", N_("Auto-detect"), ""}, {"xbox", N_("Xbox"), ""}, {"playstation", N_("PlayStation"), ""}, {"nintendo", N_("Nintendo"), ""}}),
        Choice("display.prompts", N_("Button prompts"), N_("Which buttons the game shows on screen."),
               {{"auto", N_("Auto"), N_("Follows the device you are using.")}, {"xbox", N_("Xbox"), ""}, {"playstation", N_("PlayStation"), ""},
                {"nintendo", N_("Nintendo"), ""}, {"deck", N_("Steam Deck"), ""}, {"keyboard", N_("Keyboard"), ""}}),
        Choice("display.prompt_style", N_("Button icon style"), "", {{"default", N_("Color"), ""}, {"white", N_("White"), ""}, {"outline", N_("Outline"), ""}}).Adv(),
        device,
        setup,
        Toggle("gamepad.pause_on_disconnect", N_("Pause when disconnected"), N_("The game pauses when the controller you play with is disconnected.")),
        Toggle("gamepad.background", N_("Controller in background"), N_("The controller still plays while another window is active."))
            .Off([] { return xsgcfg::Get("game.unfocused") == "pause" ? N_("The game pauses in the background (Display, When in background).") : nullptr; }).Adv(),
        Head(N_("Mouse")),
        Toggle("mouse.enabled", N_("Mouse input"), N_("Left click confirms, right click cancels, the wheel scrolls, the middle button opens the menu.")),
        Choice("mouse.field", N_("Movement"), N_("How you walk with the mouse."),
               {{"hold", N_("Hold to move"), N_("Walks toward the cursor while the button is held, and runs when it is far.")}, {"click", N_("Click to move"), N_("Walks to a spot, or up to a person to talk.")},
                {"off", N_("Off"), ""}}).Off(walk),
        Toggle("mouse.hover", N_("Hover to select in battle"), N_("Pointing at an entry in battle selects it and a click confirms. Off: only a click selects.")).Off(mouse),
        Toggle("mouse.click_advances", N_("Click to advance text"), N_("A click anywhere turns the page during dialogue.")).Off(mouse),
        Slide("mouse.run_radius", N_("Run distance"), N_("How far from your character the cursor has to be before they run."), 16, 400, 8, N_("%d")).Off(mouse).Adv(),
        Slide("mouse.hide_after", N_("Hide cursor after"), N_("Hides the mouse pointer when it has not moved for this long."), 0, 30, 1, N_("%d s"), NC_("slider minimum", "Never")).Adv(),
        Head(N_("A.G.W.S. Battle")),
        Choice("game.agws_controls", N_("Control scheme"), "",
               {{"pc", N_("Modern"), N_("One stick or the keys move, the other stick or the mouse turns.")},
                {"sticks", N_("Tank controls"), N_("Like on the PS2: each stick drives one side.")}}),
        Slide("mouse.turn_speed", N_("Mouse sensitivity"), "", 20, 300, 10, N_("%d%%")).Off(mouse),
        Head(N_("Key bindings")),
        profile,
        Bind(N_("Confirm / Interact"), "CIRCLE", N_("Confirms, turns the page, opens doors and chests. An attack button in battle. It confirms in these menus too.")),
        Bind(N_("Cancel / Back"), "CROSS", N_("Goes back. In battle it opens the command menu or ends the turn. It goes back in these menus too.")),
        Bind(N_("Menu / Skip cutscene"), "TRIANGLE", N_("Opens the menu while you explore. Hold it to skip a cutscene. An attack button in battle.")),
        Bind(N_("Shoot"), "SQUARE", N_("Shoots at things you can destroy. An attack button in battle.")),
        Bind(N_("Walk"), "R2", N_("Hold it to walk instead of running.")),
        Bind(N_("Previous page / Show names"), "L1", N_("The previous page or character. In battle it shows or hides the names of the attacks.")),
        Bind(N_("Next page / Boost"), "R1", N_("The next page or character. In battle, hold it to boost.")),
        Bind(N_("Pause"), "START", N_("The game's own pause screen.")),
        Bind(N_("Move up"), "UP", ""),
        Bind(N_("Move down"), "DOWN", ""),
        Bind(N_("Move left"), "LEFT", ""),
        Bind(N_("Move right"), "RIGHT", ""),
        Bind(N_("Camera left"), "RS_LEFT", N_("Turns the third-person camera, as the right stick does. The arrow keys do it too.")).Adv(),
        Bind(N_("Camera right"), "RS_RIGHT", N_("Turns the third-person camera, as the right stick does. The arrow keys do it too.")).Adv(),
        Bind(N_("Camera up"), "RS_UP", N_("Tilts the third-person camera, as the right stick does. The arrow keys do it too.")).Adv(),
        Bind(N_("Camera down"), "RS_DOWN", N_("Tilts the third-person camera, as the right stick does. The arrow keys do it too.")).Adv(),
        Bind(N_("L2"), "L2", N_("Hardly used by the game.")).Adv(),
        Bind(N_("L3"), "L3", N_("Auto battle in fights.")),
        Bind(N_("R3"), "R3", N_("Turns the third-person camera behind your character (Gameplay, Camera).")),
        Bind(N_("Select"), "SELECT", N_("Not used by itself.")).Adv(),
        Head(N_("Key bindings: A.G.W.S. Battle")),
        Bind(N_("Left weapon"), "WEAPON_LEFT", N_("Also the left mouse button.")).Adv(),
        Bind(N_("Right weapon"), "WEAPON_RIGHT", N_("Also the right mouse button.")).Adv(),
        Bind(N_("Combined weapon"), "WEAPON_BOTH", N_("Fires a two-handed weapon, or the combined attack some pairs of weapons have. Also the middle mouse button.")).Adv(),
        Bind(N_("Boost"), "BOOST", N_("Tap to dash. Hold to keep boosting while the booster lasts.")).Adv(),
        Bind(N_("Jump"), "JUMP", N_("Jumps and turns toward the opponent.")).Adv(),
        Bind(N_("Brake"), "BRAKE", N_("Stops at once.")).Adv(),
        Bind(N_("Drop weapon"), "THROW", N_("Hold it and press a weapon's button to throw that weapon away.")).Adv(),
        Bind(N_("Turn left"), "TURN_LEFT", N_("For playing without a mouse.")).Adv(),
        Bind(N_("Turn right"), "TURN_RIGHT", N_("For playing without a mouse.")).Adv(),
        Head(N_("Port controls")),
        Bind(N_("Fast-forward"), "FAST_FORWARD", N_("Runs the game faster (Gameplay, Fast-forward).")),
        Bind(N_("Large map"), "LARGE_MAP", N_("While you explore.")),
        Bind(N_("Minimap on or off"), "MINIMAP", N_("Shows or hides the minimap (Interface, Map).")).Adv(),
        Bind(N_("Current goal"), "GOAL", N_("Shows the story's current goal.")),
        Bind(N_("Quick heal"), "QUICK_HEAL", N_("Heals the party while you explore (Interface, Quick heal)."))
            .If([] { return xsgcfg::ModernUi() && xsgcfg::Get("game.quick_heal") != "off"; }),
        Bind(N_("Quick save"), "QUICK_SAVE", N_("Saves to the quick save slot while you explore. F5 always does it too.")),
        Bind(N_("Photo mode"), "PHOTO_MODE", N_("Opens photo mode, which is also on the pause screen. The game stands still while it is open.")).Off(nophoto),
        Bind(N_("Pause screen"), "PAUSE_MENU", N_("This port's pause screen, with the map, the goal and the settings.")),
        Bind(N_("Screenshot"), "SCREENSHOT", ""),
        Bind(N_("Inspector"), "INSPECTOR", N_("Opens and closes the inspector (Interface). On a controller View with LB and RB held does it too.")).If([] { return xsgcfg::GetBool("display.inspector"); }),
        Bind(N_("Next control profile"), "NEXT_PROFILE", N_("Switches to the next control profile while you play.")).Adv(),
        Head(N_("Shortcuts")),
        Keys(N_("Settings"), kSettingsWhy, "F1"),
        Keys(N_("Quick save"), "", "F5"),
        Keys(N_("Quick load"), "", "F9"),
        Keys(N_("Performance overlay"), "", "F10"),
        Keys(N_("Fullscreen"), kFullscreenToo, "F11"),
        Head(N_("Reset")),
        Act(N_("Reset keyboard bindings"), N_("Restores the default keys and modes. In these menus Enter, Esc, the arrow keys and the mouse work whatever is bound."), [] {
            AskYes(_("Reset keyboard bindings?"), _("Your own key bindings will be lost."), _("Reset"), [] { xsginput::ResetBinds(true, false); });
        }),
        Act(N_("Reset controller bindings"), N_("Restores the default buttons and modes. In these menus the d-pad, the left stick and View work whatever is bound."), [] {
            AskYes(_("Reset controller bindings?"), _("Your own button bindings will be lost."), _("Reset"), [] { xsginput::ResetBinds(false, true); });
        }),
        Head(N_("Photo mode")),
        Toggle("display.photo_double", N_("Double-size pictures"), N_("Photo mode takes its pictures at twice the size of the window. They take longer.")).Off(nophoto).Adv(),
    }});

    // ---- Accessibility: each is as the game is until it is changed.  The rows from other sections are repeated here, to have them together.
    const auto modern = [] { return xsgcfg::ModernUi(); };
    const auto shakes = [] { return xsgcfg::GetInt("gamepad.rumble") > 0 ? nullptr : N_("Vibration is off."); };
    const auto aloud = [] { return xsgcfg::GetBool("audio.read_aloud") ? nullptr : N_("Read menus aloud is off."); };
    s.push_back({N_("Accessibility"), ic::kEye, {
        Head(N_("Motion and light")),
        Slide("display.screen_shake", N_("Screen shake"), N_("How much the camera shakes in fights and cutscenes: when a blow lands, in earthquakes and explosions."), 0, 100, 10, N_("%d%%"), NC_("slider minimum", "Off")),
        Slide("display.flashes", N_("Flash brightness"), N_("How bright full-screen flashes are in fights and cutscenes. Even at the lowest setting a flash still shows, "
              "only dimmer. A fade to white between two scenes stays as it is."), 20, 100, 10, N_("%d%%"))
            .Off([] { return xsgdraw::Engine() ? nullptr : N_("Needs the PC graphics engine."); }),
        Toggle("display.ui_motion", N_("Interface animations"), N_("Turn this off if moving menus bother you.")).If(modern),
        Head(N_("Vibration")),
        Slide("gamepad.rumble", N_("Vibration"), N_("How strongly the controller vibrates."), 0, 100, 10, N_("%d%%"), NC_("slider minimum", "Off")),
        Slide("gamepad.rumble_heavy", N_("Heavy rumble"), N_("The controller's strong motor: blows, falls, explosions."), 0, 100, 10, N_("%d%%"), NC_("slider minimum", "Off")).Off(shakes),
        Slide("gamepad.rumble_light", N_("Light rumble"), N_("The controller's fine motor: a short buzz."), 0, 100, 10, N_("%d%%"), NC_("slider minimum", "Off")).Off(shakes),
        Head(N_("Color and text")),
        Toggle("display.color_safe", N_("Color-blind-safe marks"), N_("Marks told apart by color alone take colors that every kind of color blindness keeps apart: people and "
               "enemies on the maps, sides and states in fights, the HP a bar just lost, the kinds of moves. A ring marks enemies on the maps, a warning sign "
               "a party member low on HP.")).If(modern),
        Slide("display.text_size", N_("Text size"), N_("The size of what people say, of the subtitles in cutscenes and movies, and of the menus' and the fights' text as far as there is room. Long lines wrap."), 80, 150, 10, N_("%d%%")).If(modern),
        Toggle("display.subtitle_backing", N_("Subtitle background"), N_("A dark band behind subtitles, so they stay readable on bright scenes.")).If(modern),
        Head(N_("Reading aloud")),
        Toggle("audio.read_aloud", N_("Read menus aloud"), kAloudHow).If(modern),
        Toggle("audio.read_talk", N_("Read unvoiced dialogue"), N_("Also reads what people say in the field, where the game has no voice for it; off, only who speaks is said. Scenes keep their own voices.")).Off(aloud).If(modern),
        Slide("audio.speech_rate", N_("Speech rate"), N_("How fast the voice reads."), 50, 300, 10, N_("%d%%")).Off(aloud).If(modern),
        Head(N_("Controls")),
        Choice("game.skip", N_("Skip cutscenes"), N_("How the Menu / Skip cutscene button skips a cutscene. A click on the prompt skips it too."),
               {{"hold", N_("Hold"), N_("Hold the button for a second.")}, {"press", N_("Press"), N_("Press it while the prompt shows. The first press shows it.")}}),
        Choice("game.turbo_toggle", N_("Fast-forward mode"), "",
               {{"0", N_("Hold"), N_("Runs while you hold it.")}, {"1", N_("Toggle"), N_("One press starts it, another one stops it.")}}),
        Choice("mouse.pointer_size", N_("Pointer size"), "", {{"system", N_("System"), N_("Your system's pointer.")}, {"large", N_("Large"), N_("Twice the size.")},
                                                         {"larger", N_("Extra large"), N_("Three times the size.")}}).Off(mouse),
    }});

    // ---- Cheats
    const std::vector<Opt> rates = {{"1", N_("Normal"), N_("As in the game.")}, {"2", N_("2x"), ""}, {"3", N_("3x"), ""}, {"5", N_("5x"), ""}, {"10", N_("10x"), ""}};
    const auto of_two = [](int v, int most) { return Group(v) + " / " + Group(most); };
    s.push_back({N_("Cheats"), ic::kMagicWand, {
        Head(N_("Saves")),
        Info(N_("This game"), N_("Once a game has used a cheat, the saves made from it carry a mark."),
             [] { return std::string(!InGame() ? _("No game running") : S().cheats.used ? _("Marked as played with cheats") : _("No cheats used")); }),
        Head(N_("Once")),
        Cheat(PM_CHEATS_MONEY, N_("Add 100,000 G"), N_("Money stops at 999,999,999 G, as in the game.")),
        Cheat(PM_CHEATS_ITEMS, N_("Stock up on items"), N_("99 of every item you have and of every item sold in shops. Equipment and key items are not included.")),
        Cheat(PM_CHEATS_POINTS, N_("Add 1,000 points"), N_("T.Pts, E.Pts and S.Pts for every character.")),
        Cheat(PM_CHEATS_LEVEL, N_("Level up everyone"), N_("Every character gains one level, with the stats and Skills it brings.")),
        Cheat(PM_CHEATS_HEAL, N_("Restore HP and EP"), N_("Everyone, also in the middle of a fight. Fallen characters stay down in a fight.")),
        Head(N_("While on")),
        CheatToggle("cheat.one_hit", N_("One-hit kills"), N_("Every enemy the party hits falls. Enemies the story keeps unbeatable stay so.")),
        CheatToggle("cheat.no_encounters", N_("No enemy encounters"), N_("Walking into an enemy starts no fight. Fights the story starts still happen.")),
        CheatToggle("cheat.party_haste", N_("Party haste"), N_("The party gets its turns about twice as often, as under Haste.")),
        CheatToggle("cheat.no_damage", N_("No damage"), N_("The party loses no HP, also in an A.G.W.S. Fights the story lets you lose, or in which you cannot hurt the enemy, stay as they are.")),
        CheatToggle("cheat.no_ailments", N_("No status ailments"), N_("Poison, Stop and the other bad states do not affect the party. Fights the story lets you lose stay as they are.")),
        CheatToggle("cheat.keep_items", N_("Unlimited items"), N_("Using an item, in a fight or in the menu, does not use it up. Selling one still does.")),
        CheatToggle("cheat.keep_ep", N_("Unlimited EP"), N_("Ethers and everything else that costs EP cost the party nothing.")),
        CheatToggle("cheat.boost", N_("Boost always ready"), N_("Every character can Boost at any time in a fight.")),
        Head(N_("After a fight")),
        CheatChoice("cheat.drops", N_("Item drops"), N_("What the enemies leave behind."),
                    {{"off", N_("Normal"), N_("As in the game.")}, {"always", N_("Always"), N_("Every enemy that carries an item drops one. A rare one comes as often as in the game.")},
                     {"rare", N_("Always rare"), N_("The rare item where an enemy has one, its usual one otherwise.")}}),
        CheatChoice("cheat.exp_rate", N_("Experience gained"), N_("On top of the difficulty. A character's experience stops at 9,999,999."), rates),
        CheatChoice("cheat.money_rate", N_("Money gained"), N_("On top of the difficulty. Money stops at 999,999,999 G."), rates),
        CheatChoice("cheat.points_rate", N_("Points gained"), N_("T.Pts, E.Pts and S.Pts, on top of the difficulty. Each stops at 9,999."), rates),
        Head(N_("Money and items")),
        CheatValue(N_("Money"), N_("Hold an arrow to change it faster, or select it to type an amount."), PM_CHEATS_V_MONEY, 100,
                   [] { return S().cheats.money; }, [] { return std::pair<int, int>(0, PM_CHEATS_MONEY_MAX); }, [](int v) { return Group(v) + " G"; }),
        CheatPick(N_("Item"), N_("The item the count below is for. Select it to find one by name."), &g_cheat_item, [] { return S().cheats.n_items; },
                  [](int i) { return std::string(S().cheats.n_items ? S().cheats.item[i].name : ""); }, CheatAskItem),
        CheatValue(N_("Count"), N_("How many of it you carry, up to 99."), PM_CHEATS_V_ITEM, 1, [] { return CheatItem().count; },
                   [] { return std::pair<int, int>(0, PM_CHEATS_STACK); }),
        Head(N_("Characters")),
        CheatPick(N_("Character"), N_("The character the rows below are for. Select it to choose from a list."), &g_cheat_who, [] { return S().cheats.n_members; },
                  [](int i) { return std::string(S().cheats.n_members ? S().cheats.member[i].name : ""); }, CheatAskWho),
        CheatMember(N_("Level"), N_("Levels only go up, each with the stats and Skills it brings, as experience would give them."), PM_CHEATS_V_LEVEL, 1,
                    [](const PmCheatsMember& m) { return m.level; }, [](const PmCheatsMember& m) { return std::pair<int, int>(std::max(1, m.level), PM_CHEATS_LEVEL_MAX); }),
        CheatMember(N_("HP"), N_("Up to the character's most, with what they wear."), PM_CHEATS_V_HP, 1, [](const PmCheatsMember& m) { return m.hp; },
                    [](const PmCheatsMember& m) { return std::pair<int, int>(1, std::max(1, m.hp_max)); },
                    [of_two](int v) { return of_two(v, CheatWho().hp_max); }),
        CheatMember(N_("EP"), N_("Up to the character's most, with what they wear."), PM_CHEATS_V_EP, 1, [](const PmCheatsMember& m) { return m.ep; },
                    [](const PmCheatsMember& m) { return std::pair<int, int>(0, m.ep_max); },
                    [of_two](int v) { return of_two(v, CheatWho().ep_max); }),
        CheatMember(N_("T.Pts"), N_("Tech points, up to 9,999."), PM_CHEATS_V_TP, 10, [](const PmCheatsMember& m) { return m.points[0]; },
                    [](const PmCheatsMember&) { return std::pair<int, int>(0, PM_CHEATS_POINTS_MAX); }),
        CheatMember(N_("E.Pts"), N_("Ether points, up to 9,999."), PM_CHEATS_V_ETP, 10, [](const PmCheatsMember& m) { return m.points[1]; },
                    [](const PmCheatsMember&) { return std::pair<int, int>(0, PM_CHEATS_POINTS_MAX); }),
        CheatMember(N_("S.Pts"), N_("Skill points, up to 9,999."), PM_CHEATS_V_SP, 10, [](const PmCheatsMember& m) { return m.points[2]; },
                    [](const PmCheatsMember&) { return std::pair<int, int>(0, PM_CHEATS_POINTS_MAX); }),
    }});

    // ---- Achievements (ach_ui.cpp)
    const auto ach_user = [] { return AchOn() && AchNow().user[0]; };
    s.push_back({N_("Achievements"), ic::kStar, {
        Toggle("achievements.enabled", N_("RetroAchievements"), N_("Unlocks the achievements of the set at retroachievements.org as you play. Needs an account there and "
               "a connection. Casual mode only; nothing changes in the game.")),
        Info(N_("Account"), "", AchAccount).If(AchOn),
        Act(N_("Log in"), N_("Your name and password at retroachievements.org. The password is sent there once and stored nowhere."), AchLogin)
            .If([ach_user] { return AchOn() && !ach_user() && AchNow().status != ACH_ST_LOGGING_IN; }),
        Act(N_("Log out"), N_("Forgets your login on this PC."), AchLogout).If(ach_user),
        Info(N_("This game"), N_("Shown in full on the Progress page."), AchSummary).If([] { return AchOn() && !AchSummary().empty(); }),
        Info(N_("Last message"), "", [] { return std::string(AchNow().message); }).If([] { return AchOn() && AchNow().message[0] && AchNow().status != ACH_ST_ACTIVE; }),
        Toggle("achievements.notices", N_("Unlock notices"), N_("A notice with the badge at the top of the screen when you unlock one.")).If(AchOn),
        Toggle("achievements.presence", N_("Share what you are doing"), N_("Your profile on the site shows where you are in the game.")).If(AchOn),
    }});
    s.push_back({N_("Mods"), ic::kPackage, {}, ModsPane});

    // ---- About
    s.push_back({N_("About"), ic::kInfo, {
        Info(N_("Version"), "", xsgmenu::Version),
        Toggle("game.update_check", N_("Check for updates"), N_("At the title screen, asks this port's page on GitHub which version is the newest. Nothing about you, your PC or your game is sent, "
               "and nothing is downloaded: you get a note when there is a newer one.")),
        Info(N_("Newest version"), "", UpdateLine),
        Act(N_("Check now"), N_("Asks once, also with the setting above off."), UpdateAsk),
        Act(N_("Open the download page"), N_("Opens the newest release in your browser."), UpdateOpen).If([] { return !UpdateNew().empty(); }),
        PathRow("game.iso", N_("Game disc image"), N_("Your own copy of the game disc."), FileAsk::kOpen),
        Info(N_("Settings file"), N_("All settings are stored here. You can also edit it while the game is closed."), xsgcfg::Path),
        PathRow("game.screenshot_dir", N_("Screenshot folder"), N_("Default: a folder named xsg in your Pictures folder."), FileAsk::kFolder),
        Act(N_("Take screenshot"), N_("Saves the scene without menus. F12 does the same while you play."), [] { Toast(TS("Saved %s.", xsgmenu::Screenshot().c_str()).c_str(), false); }),
        Toggle("menu.advanced", N_("Show advanced settings"), N_("Adds more technical options to every section.")),
        Act(N_("Restart game"), N_("Some settings only apply after a restart."), [] {
            AskYes(_("Restart the game?"), InGame() ? _("Unsaved progress will be lost.") : "", _("Restart"), [] { xsgmenu::Restart(); }, InGame());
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
    // two headings only: with four, Key bindings fell below the first screen at 1920x1080
    std::vector<Row> first = {
        Act(N_("Find a setting"), N_("Type a word from its name or from what it does, such as \"tearing\", \"subtitles\" or \"camera\"."), Find),
        Head(N_("Picture and sound")),
        from("Graphics", "Graphics preset"), from("Display", "Display mode"), from("Display", "Frame rate"), from("Display", "V-Sync"),
        from("Audio", "Master volume"), from("Audio", "Music volume"),
        Head(N_("Gameplay")),
        from("Gameplay", "Difficulty"), from("Gameplay", "Battle speed"), from("Gameplay", "Text speed"), from("Gameplay", "Text size"),
        from("Interface", "Language"),
        from("Gameplay", "Camera mode"),
        Act(N_("Key bindings"), N_("Every key and button, in Controls."), [] { Jump("Controls", "Key bindings"); }),
    };
    s.insert(s.begin(), Section{N_("Essentials"), ic::kSparkle, std::move(first)});
    s.insert(s.begin() + 1, Section{N_("Search results"), ic::kMagnifyingGlass, {}, nullptr, true});   // Find's; not in the column while empty

    // ---- the finer rows of a section behind its last one
    for (size_t i = 0; i < s.size(); ++i) {
        bool any = false;
        for (const Row& r : s[i].rows) any = any || r.advanced;
        if (!any) continue;
        Row more = Choice("", kMore, N_("Finer and more technical settings of this section. \"Show advanced settings\" in About shows them in every section."),
                          {{"0", N_("Hidden"), ""}, {"1", N_("Shown"), ""}});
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
std::string Plain(const std::string& t) {   // letters and figures in capitals, é and ü too (xsg_lang_upper)
    std::string up(t.size() * 2 + 8, '\0'), o;
    xsg_lang_upper(up.data(), up.size(), t.c_str());
    for (const unsigned char ch : up)
        if (std::isalnum(ch) || ch >= 0x80) o += char(ch);
    return o;
}
/* The rows that have every word of `q` in their name, what they do or their choices, under their sections' names */
void Seek(const std::string& q) {
    std::vector<std::string> words;
    for (size_t at = 0; at < q.size();) {
        const size_t end = std::min(q.find(' ', at), q.size());
        std::string w = Plain(q.substr(at, end - at));
        if (w.size() > 3 && w.back() == 'S') w.pop_back();     // "subtitles" finds "Subtitle background"
        if (!w.empty()) words.push_back(w);
        at = end + 1;
    }
    if (words.empty()) return;
    std::vector<Section>& all = Sections();
    /* Words players use for a whole section or a place in it, which no row says ("mods", "rebind"), and words for what the rows
       call otherwise ("widescreen": the aspect ratio).  The English words and the language's own both count. */
    static const struct { const char* words; const char* section; const char* head; } kPlaces[] = {
        // TR: search words for the key bindings, typed into "Find a setting": your language's own, one or several separated by spaces, no capitals needed (the English ones work as well)
        {NC_("search words", "rebind remap keybinding binding keybind"), "Controls", "Key bindings"},
        // TR: search words for the Mods section (texture packs), separated by spaces
        {NC_("search words", "texturepack"), "Mods", ""}};
    static const struct { const char* words; const char* also; } kAlso[] = {
        // TR: search words that mean the aspect ratio setting, separated by spaces
        {NC_("search words", "widescreen"), "aspect"},
        // TR: search words that mean the HDR settings, separated by spaces (the English "brightnes" is cut short on purpose: it finds "brightness")
        {NC_("search words", "brightnes"), "hdr"},
        // TR: search words that mean the sound output device, separated by spaces
        {NC_("search words", "headphone speaker"), "outputdevice"},
        // TR: search words that mean the developer inspector, separated by spaces
        {NC_("search words", "debug"), "inspector"}};
    const auto any = [](const char* words, const std::string& w) {   // w is one of them, in English or in the language
        for (const char* list : {words, C_("search words", words)}) {
            const std::string l = list;
            for (size_t at = 0; at < l.size();) {
                const size_t end = std::min(l.find(' ', at), l.size());
                std::string one = Plain(l.substr(at, end - at));
                if (!one.empty() && w == one) return true;
                if (one.size() > 3 && one.back() == 'S') one.pop_back();      // as the typed words lost theirs
                if (!one.empty() && w == one) return true;
                at = end + 1;
            }
        }
        return false;
    };
    std::string whole;
    for (const std::string& w : words) whole += w;
    for (const auto& p : kPlaces)
        if (any(p.words, whole)) return Jump(p.section, p.head);
    for (size_t i = 2; i < all.size(); ++i) {   // a section's own name: "mods", "controls", "audio", or as the language says it
        for (const char* name : {all[i].name, _(all[i].name)}) {
            std::string n = Plain(name);
            if (n.size() > 3 && n.back() == 'S') n.pop_back();
            if (whole == n) return Jump(all[i].name, "");
        }
    }
    std::vector<Row> found;
    std::vector<std::string> had;
    for (size_t i = 2; i < all.size(); ++i) {   // past Essentials and the results: each row where it lives
        bool named = false;
        for (const Row& r : all[i].rows) {
            if (r.kind == Row::kHead || r.name == kMore || (r.shown && !r.shown())) continue;
            std::string hay = r.key + " " + r.name + " " + r.help + " " + r.cost;
            for (const Opt& o : r.opts) hay += std::string(" ") + o.label + " " + o.help;
            hay += std::string(" ") + _(r.name) + " " + _(r.help) + " " + _(r.cost);   // and as the language says it
            for (const Opt& o : r.opts) hay += std::string(" ") + Label(o) + " " + _(o.help);
            hay = Plain(hay);
            bool all_ = true;
            for (const std::string& w : words) {
                bool has = hay.find(w) != std::string::npos;
                for (const auto& a : kAlso) has = has || (any(a.words, w) && hay.find(Plain(a.also)) != std::string::npos);
                all_ = all_ && has;
            }
            const std::string id = r.key + "/" + r.name;
            if (!all_ || std::find(had.begin(), had.end(), id) != had.end()) continue;   // Accessibility repeats some
            had.push_back(id);
            if (!named) found.push_back(Head(all[i].name)), named = true;
            found.push_back(r);
        }
    }
    if (found.empty()) {
        Toast(TS("No setting has \"%s\" in it.", q.c_str()).c_str(), true);
        return;
    }
    all[1].rows = std::move(found);
    g_section = 1, g_sel[1] = 0, g_list[1] = List(), g_in_rows = true;
}
void Find() {
    AskField(_("Find a setting"), _("A word from its name or from what it does."), _("Find"), false, 40, [](const std::string& q) {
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
    if (const xsgcfg::Meta* m = MetaOf(r); m && !m->live) Toast(_("Restart the game to apply this."), false, false);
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
        return i >= 0 ? Label(r.opts[size_t(i)]) : r.kind == Row::kToggle ? (v == "0" || v == "off" ? _("Off") : _("On")) : r.key.empty() ? _("Custom") : v;
    }
    case Row::kSlide: {
        const int n = std::atoi(v.c_str());
        if (r.zero && n <= r.lo) return C_("slider minimum", r.zero);   // TR: slider minimum: a slider at its lowest ("Off": its gender may differ from a switch's)
        char b[64];
        TF(b, sizeof b, r.fmt, r.whole ? (n * 100 + r.whole / 2) / r.whole : n);   // a table's format: "%d%%", "%d%% in"
        return b;
    }
    case Row::kPath: return v.empty() ? _("Default") : v;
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
const char* NameOf(uint32_t mask) {
    for (const Section& s : Sections())
        for (const Row& r : s.rows)
            if (r.kind == Row::kBind && r.mask == mask) return r.name;
    return N_("another button");
}

/* ------------------------------------------------------------- drawing */
constexpr float kRowH = 54;

/* The right part of a row: what it is set to, and how to change it.  Every value ends at the same line, focused or not;
   what the focus adds stands around it. */
constexpr float kPad = 44;      // from there to the row's end: the right arrow's

float ChoiceW(const std::string& s, float room) { return std::min(TextW(kRow, s.c_str()), room); }

/* What a slider's bar leaves free for its value: the same whatever the value is, so the bar never moves */
float SlideRoom(const Row& r) {
    return std::max(92.0f, r.zero ? TextW(kRow, C_("slider minimum", r.zero)) + 24 : 0.0f);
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
        Text(kRow, sw.x - 16, q.cy(), on ? ink : ink2, on ? _("On") : _("Off"), kRt);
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
    case Row::kAct:
        if (r.get) Text(kRow, q.r(), q.cy(), ink, s.c_str(), kRt, q.w);   // a choice of its own: what it is now
        Icon(kIcoS, ic::kCaretRight, q.r() + 21 - 12 * (1 - Ease(Key(r.name, 6), focus ? 1.0f : 0.0f, 22)), q.cy(), ink2);
        break;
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

/* A binding's three cells and its menu's button; returns the one clicked (3: the menu's) or -1. */
constexpr float kMoreW = 34;     // the row's menu: its button at the end
float CellW(float cw) { return (cw - 24 - kMoreW) / 3; }
int BindCells(const Row& r, const R& q, Look l) {
    int clicked = -1;
    const Cells cells = CellsOf(r.mask);
    const float w = CellW(q.w);
    for (int i = 0; i < 3; ++i) {
        const R b{q.x + float(i) * (w + 8), q.y + 7, w, q.h - 14};
        if (Clicked(b)) g_cell = clicked = i;
        const bool on = l == kFocus && i == g_cell;
        const bool lit = l != kPlain && Over(b);       // a click there asks for a key at once
        Fill(b, on ? c::kInk : l == kFocus ? Fade(c::kInk, lit ? 0.34f : 0.18f) : c::kWell, 7);
        if (lit && l != kFocus) Stroke(b, c::kText3, 1.5f, 7);
        if (!cells.cell[i].set) { Text(kLabel, b.cx(), b.cy(), l == kFocus && !on ? Fade(c::kInk, 0.5f) : c::kText3, "\xe2\x80\x93", kC); continue; }
        DrawCell(cells.cell[i], b.cx(), b.cy(), 30, b.w - 10, l == kFocus && !on ? c::kInk : c::kText);
    }
    const R m{q.r() - kMoreW, q.y + 7, kMoreW, q.h - 14};
    if (Clicked(m)) clicked = 3;
    const bool lit = l != kPlain && Over(m);
    if (lit) Fill(m, l == kFocus ? Fade(c::kInk, 0.34f) : c::kWell, 7);
    Icon(kIcoS, ic::kSlidersHorizontal, m.cx(), cells.more ? m.y + m.h * 0.32f : m.cy(), l == kFocus ? c::kInk : cells.more ? c::kGold : c::kText3);
    if (cells.more) {   // more bindings than the cells show: how many
        char n[8];
        std::snprintf(n, sizeof n, "+%d", cells.more);
        Text(kMicro, m.cx(), m.y + m.h * 0.84f, l == kFocus ? c::kInk : c::kGold, n, kC);
    }
    return clicked;
}

void Detail(R r, const Row& row) {
    Panel(r);
    R in = r.in(28, 28);
    const float come = In(Key("detail", int(std::strlen(row.name)), int(Key(row.name) & 0x7fffffff)), 0.16f), keep = ui.a;
    ui.a *= come;
    in.x += (1 - come) * 14;
    struct Back_ { float a; ~Back_() { ui.a = a; } } back_{keep};
    in.top(Para(kHead, in.x, in.y, in.w, c::kText, _(row.name), 2) + 14);
    if (const char* why = row.off ? row.off() : nullptr) {
        Icon(kIcoS, ic::kInfo, in.x + 13, in.y + 15, c::kWarn);
        in.top(std::max(30.0f, Para(kBody, in.x + 36, in.y, in.w - 36, c::kWarn, _(why), 3)) + 14);
    }
    if (row.key == "audio.read_aloud" && AloudMute()) {   // on, and nothing speaks: said where it is turned on, for who sets it up
        Icon(kIcoS, ic::kInfo, in.x + 13, in.y + 15, c::kWarn);
        in.top(std::max(30.0f, Para(kBody, in.x + 36, in.y, in.w - 36, c::kWarn, _("No voice was found on this system, so nothing is read aloud."), 3)) + 14);
    }
    if (*row.help) in.top(Para(kBody, in.x, in.y, in.w, c::kText2, _(row.help), 10) + 20);
    if (g_in_rows && AloudOn()) {   // what it does, and what the value chosen means
        std::string help = *row.help ? _(row.help) : "";
        const std::string now = Value(row);
        for (const Opt& o : row.opts)
            if (o.value == now && *o.help) help += (help.empty() ? "" : " ") + std::string(_(o.help));
        AloudHelp(help);
    }
    if (row.kind == Row::kBind) BindDetail(in, row.mask);
    else if (StickRow(row.key)) StickPicture(in);   // to see what the stick does, and a drifting one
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
        for (const Opt& o : row.opts) h += 34 + (*o.help ? Para(kBody, 0, 0, in.w - 16, 0, _(o.help), 4, false) : 0) + 12;
        const bool all = h < in.h - 190;
        for (const Opt& o : row.opts) {
            const bool on = o.value == v;
            if (!all && !on) continue;
            const float ph = *o.help ? Para(kBody, 0, 0, in.w - 16, 0, _(o.help), 4, false) : 0;
            const R q = in.top(34 + ph, 12);
            Fill({q.x, q.y + 3, 3, q.h - 4}, on ? c::kGold : c::kLine);
            Text(kRowB, q.x + 16, q.y + 16, on ? c::kGold : c::kText, Label(o), kL, q.w - 16);
            if (ph > 0) Para(kBody, q.x + 16, q.y + 34, q.w - 16, c::kText2, _(o.help), 4);
        }
        in.top(6);
    }
    const auto note = [&](const char* icon, const char* s, ImU32 col) {
        Icon(kIcoS, icon, in.x + 13, in.y + 15, col);
        in.top(std::max(30.0f, Para(kBody, in.x + 36, in.y, in.w - 36, c::kText2, s, 4)) + 12);
    };
    if (*row.cost) note(ic::kGauge, _(row.cost), c::kText3);
    if (const xsgcfg::Meta* m = MetaOf(row)) {
        if (!m->live) note(ic::kArrowsClockwise, _("Applies after a restart."), c::kText3);
        if (row.kind != Row::kPath && row.kind != Row::kInfo && m->def != v) {
            const std::string std_ = TS("Default: %s", Shown(row, m->def).c_str());
            Text(kLabel, in.x, r.b() - 34, c::kText3, std_.c_str(), kL, in.w);
        }
    }
}

/* What a press or a click on the row does. */
void Activate(const Row& r) {
    if (r.off && r.off()) { Toast(_(r.off()), true); return; }
    switch (r.kind) {
    case Row::kToggle: Put(r, xsgcfg::GetBool(r.key.c_str()) ? "0" : "1"); Sfx(PM_SFX_OK); break;
    case Row::kChoice: {
        const int i = OptOf(r, Value(r)), n = int(r.opts.size());
        Sfx(PM_SFX_OK);
        if (n == 2) { Put(r, r.opts[size_t(i == 0 ? 1 : 0)].value); break; }
        std::vector<std::string> names;
        for (const Opt& o : r.opts) names.push_back(Label(o));
        AskChoice(_(r.name), names, [&r](int k) { Put(r, r.opts[size_t(k)].value); }, std::max(0, i));
        break;
    }
    case Row::kAct:
    case Row::kNumber:
    case Row::kPath: Sfx(PM_SFX_OK); r.act(); break;
    case Row::kBind: BindStart(r.mask, _(r.name), g_cell); break;
    default: break;
    }
}

/* Read aloud: the heading the focused row stands under when it is another one, where it is among the rows, why it is off */
void RowAloud(const std::vector<const Row*>& rows, int at, const R& area, bool can) {
    static const Row* under = nullptr;
    static int of = -1;
    const Row* head = nullptr;
    int n = 0, k = 0;
    for (int i = 0; i < int(rows.size()); ++i) {
        if (rows[size_t(i)]->kind == Row::kHead) { if (i < at) head = rows[size_t(i)]; continue; }
        if (i == at) k = n;
        ++n;
    }
    if (head && (head != under || of != g_section)) AloudPage(_(head->name));
    under = head, of = g_section;
    AloudList(k, n, area);
    if (!can) AloudWhy(_(rows[size_t(at)]->off()));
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
            Hint(kOk, _("Change"));
            Hint(kAlt, _("Clear"));
            Hint(kAlt2, C_("more choices", "More"));
            if (Hit(kAlt)) BindClear(r.mask, g_cell);
            if (Hit(kAlt2)) Sfx(PM_SFX_OK), BindMenu(r.mask, _(r.name));
        } else {
            if (r.kind == Row::kPath) Hint(kOk, _("Browse"));
            else if (r.kind != Row::kInfo && r.kind != Row::kKeys && r.kind != Row::kSlide) Hint(kOk, r.kind == Row::kAct ? _("Select") : _("Change"));
            if (changed) {
                Hint(kAlt, _("Reset to default"));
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
            Heading(q.x + 16, q.b() - 19, _(r.name), binds ? 0 : q.w - 32);
            if (binds) {
                static const char* const k[] = {N_("Primary"), N_("Secondary"), N_("Controller")};   // TR: the heads of the key bindings' three columns
                const float x = q.r() - 16 - cw, w = CellW(cw);
                for (int j = 0; j < 3; ++j) Text(kMicro, x + float(j) * (w + 8) + w * 0.5f, q.b() - 19, c::kText3, _(k[j]), kC);
            }
            continue;
        }
        const R hot = q.in(0, 2);
        const bool over = area.has(ui.nav.mouse) && Over(hot), chosen = g_in_rows && i == sel;
        if (over && ui.nav.click) sel = i, g_in_rows = true;
        const Look look = i == sel ? (g_in_rows ? kFocus : kCurrent) : over && g_drag.empty() && !l.dragging ? kHover : kPlain;
        const bool can = !(r.off && r.off());
        Slab(hot, look);
        if (look == kFocus && AloudOn()) RowAloud(rows, i, area, can);
        const R ctl{q.r() - (r.kind == Row::kBind ? 16 : kPad) - cw, q.y, cw, q.h};
        const bool arrows = r.kind == Row::kChoice || r.kind == Row::kNumber;
        const float text = arrows ? ctl.r() - 48 - ChoiceW(Shown(r, Value(r)), cw - 34) : ctl.x;    // the name has what the value leaves
        Text(kRow, q.x + 16, q.cy(), InkOf(look == kCurrent ? kPlain : look, can), _(r.name), kL, text - q.x - 28);
        if (r.kind == Row::kBind) {
            if (const int cell = BindCells(r, ctl, look); cell >= 0 && over) cell < 3 ? BindStart(r.mask, _(r.name), cell) : (Sfx(PM_SFX_OK), BindMenu(r.mask, _(r.name)));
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
void QuitTitle() { AskYes(_("Quit to title?"), _("Unsaved progress will be lost."), _("Quit"), ToTitle, true); }

struct Entry { const char* name; const char* icon; int section; void (*act)(); bool gap; };
void Column(const R& r) {
    std::vector<Entry> e;
    const bool alone = S().core.screen == PM_SCREEN_SYSTEM, paused = alone && InGame();   // paused: the pause page has the ways out
    if (alone && !paused) e.push_back({N_("Back"), ic::kPlay, -1, CloseMenu, false});
    const std::vector<Section>& s = Sections();
    for (size_t i = 0; i < s.size(); ++i)
        if (Listed(s[i])) e.push_back({s[i].name, s[i].icon, int(i), nullptr, alone && !paused && e.size() == 1});
    bool gap = true;
    if (!alone && InGame() && xsgui::PhotoReady(true)) e.push_back({N_("Photo mode"), ic::kImage, -1, xsgui::PhotoLater, gap}), gap = false;
    if (xsgmenu::RestartPending()) e.push_back({N_("Restart now"), ic::kArrowsClockwise, -1, [] { Sections().back().rows.back().act(); }, gap}), gap = false;
    if (!paused) {
        if (InTheater()) e.push_back({N_("Back to the Theater"), ic::kHouse, -1, ToTitle, gap}), gap = false;
        else if (InGame()) e.push_back({N_("Quit to title"), ic::kHouse, -1, QuitTitle, gap}), gap = false;
        e.push_back({N_("Quit to desktop"), ic::kSignOut, -1, QuitDesktop, gap});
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
        if (l == kFocus) AloudList(i, n, r);
        Icon(kIcoS, x.icon, q.x + 26, q.cy(), InkOf(l));
        Text(kRow, q.x + 52, q.cy(), InkOf(l), _(x.name), kL, q.w - 62);
    }
    if (e[size_t(g_col)].section >= 0) g_section = e[size_t(g_col)].section;
    if (g_section != was) g_drag.clear();
    if (act >= 0) {
        if (e[size_t(act)].section < 0) e[size_t(act)].act();
        else if (!ui.nav.click) g_in_rows = true, Eat(), Sfx(PM_SFX_OK);   // a click only shows the section
    }
    if (!g_in_rows) Hint(kOk, e[size_t(g_col)].section >= 0 ? _("Open") : _("Choose"));
}

}  // namespace

bool InTheater() { return S().core.screen == PM_SCREEN_SYSTEM && S().core.arg == 2; }
void QuitToTitle() { InTheater() ? ToTitle() : QuitTitle(); }
void QuitDesktop() {
    const bool loses = InGame() && !InTheater();
    AskYes(_("Quit to desktop?"), loses ? _("Unsaved progress will be lost.") : "", _("Quit"), [] { xsgmenu::Quit(); }, loses);
}
bool RestartPending() { return xsgmenu::RestartPending(); }
void RestartNow() { Sections().back().rows.back().act(); }
const char* SysTitle() { return g_paused ? PauseTitle() : _("Settings"); }

void ApplyLook(const char* value) {
    for (const Look_& l : kLooks)
        if (!std::strcmp(value, l.value))
            for (auto& kv : l.kv)
                if (kv[0] && !(eg::card::Why() && !std::strcmp(kv[0], "renderer.engine"))) xsgcfg::Set(kv[0], kv[1]);   // (a card the engine cannot use)
}

bool FillLook() {
    /* (Remastered alone: for the others what is new is off, as it is where the file says nothing) */
    for (const Look_& l : kLooks) {
        if (std::strcmp(l.value, "remastered")) continue;
        int there = 0, missing = 0;
        for (auto& kv : l.kv) {
            if (!kv[0]) continue;
            if (!xsgcfg::Has(kv[0])) ++missing;
            else if (xsgcfg::Get(kv[0]) == kv[1]) ++there;
            else return false;
        }
        if (!missing || there < 2 * missing) return false;
        ApplyLook(l.value);
        return true;
    }
    return false;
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
    row->opts = {{"", N_("System default"), N_("Follows the system's choice, also when it changes.")}};
    for (const std::string& n : names) row->opts.push_back({n, n.c_str(), ""});
    if (!want.empty() && std::find(names.begin(), names.end(), want) == names.end())
        row->opts.push_back({want, chosen.c_str(), N_("Not connected. The system default plays until it is back.")});
}

void PageSystem(const R& body) {
    OutputDevices();
    const bool pause = S().core.screen == PM_SCREEN_SYSTEM && InGame();     // over a running game: the pause page first
    if (Entered()) g_in_rows = false, BindCancel(), g_drag.clear(), g_paused = pause;
    if (PadSetupDraw(body)) return;   // a controller being set up (pad_setup.cpp)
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
    if (BindWaiting()) {
        if (Back() || ui.nav.click) BindCancel(), Eat(), Sfx(PM_SFX_BACK);     // Esc is BindKey's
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
            Empty(e, ic::kStar, _("Achievements unlock as you play once this is on."));
            Text(kLabel, e.cx(), e.cy() + 66, c::kText3, _("They show on the Progress page, each with its badge."), kC, e.w - 40);
        }
    }
    if (!rows.empty()) Detail(detail, *rows[size_t(std::clamp(g_sel[g_section], 0, int(rows.size()) - 1))]);
    if (g_in_rows) {
        Hint(kBack, _("Back"));
        if (Back()) g_in_rows = false;
    } else {
        if (pause) {                // to the pause page, not out
            Hint(kBack, _("Back"));
            if (Back()) g_paused = true, PauseBack();
        }
        Hint(kAlt, _("Find a setting"));
        if (Hit(kAlt) && !ui.block) Find();
    }
    Hint(kNextSub, _("Next section"));
    BindDraw();
}

const char* BindName(uint32_t target) { return _(NameOf(target)); }

}  // namespace pcui
