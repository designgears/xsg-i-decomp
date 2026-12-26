/* The native PC UI: System's Mods section.  The mods found (port/runtime/xsg_mods.h) in the order they are used,
 * each switched on or off and moved up or down, and beside them what the chosen one holds and what is wrong with it.
 * It is all [mods] settings (xsg_settings_table.h): order and off are lists of the mods' folder names, and the game
 * follows them by itself.  The guide for making mods is port/docs/MODS.md. */
#include "app.h"

#include "../menu/cfg.h"
#include "xsg_mods.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <strings.h>
#include <vector>

/* mods.c reads the settings through this (xsg_mods.h): here they are xsg-gpu's. */
extern "C" const char* xsg_mods_cfg(const char* key) { return xsgcfg::CStr(key); }
bool xsg_font_usable(const unsigned char* d, size_t n);   // font_check.cpp

namespace pcui {
namespace {

struct Kind { const char* name; const char* icon; const char* one; const char* many; };
const Kind kKinds[XSG_MOD_KINDS] = {   // in the XSG_MOD_* order
    {N_("Game files"), ic::kDisc, NN_("%d file of the disc", "%d files of the disc")},
    {N_("Texts"), ic::kBookOpen, NN_("%d file of texts", "%d files of texts")},
    {N_("Tables"), ic::kListBullets, NN_("%d table", "%d tables")},
    {N_("Textures"), ic::kImage, NN_("%d texture", "%d textures")},
    {N_("Fonts"), ic::kPencilSimple, NN_("%d font", "%d fonts")},
    {N_("Interface texts"), ic::kMonitor, NN_("%d language", "%d languages")},
    {N_("Models"), ic::kUser, NN_("%d model", "%d models")},
};

enum ItemKind { kItHead, kItAll, kItMod, kItNone, kItOpen, kItScan };
struct Item { ItemKind kind; int mod; const char* name; float h; };
constexpr float kRowH = 54, kModH = 82, kNoneH = 170;

std::vector<XsgMod> g_mods;     // as mods.c has them, in their order
unsigned g_have;                // the xsg_mods_gen they are of
unsigned g_notes;               // and the game's notes (a .glb it could not use) of
std::vector<Item> g_items;
int g_sel;
bool g_moving;                  // the chosen mod goes up and down with the focus
List g_list;

void Load() {
    const unsigned gen = xsg_mods_gen(), notes = xsg_mods_notes_stamp();
    if (gen == g_have && notes == g_notes) return;
    g_have = gen, g_notes = notes;
    g_mods.resize(size_t(xsg_mods_count()));
    for (size_t i = 0; i < g_mods.size(); ++i) xsg_mods_get(int(i), &g_mods[i]);
}
/* After a setting of ours: mods.c and the list follow in this frame, not the next. */
void Changed() {
    xsg_mods_refresh();
    Load();
}

bool AllOn() { return xsgcfg::GetBool("mods.enabled"); }

/* The comma-separated names of a list setting. */
std::vector<std::string> Names(const char* key) {
    std::vector<std::string> v;
    const std::string s = xsgcfg::Get(key);
    for (size_t i = 0; i < s.size();) {
        size_t e = s.find(',', i);
        if (e == std::string::npos) e = s.size();
        size_t a = i, b = e;
        while (a < b && s[a] == ' ') ++a;
        while (b > a && s[b - 1] == ' ') --b;
        if (b > a) v.push_back(s.substr(a, b - a));
        i = e + 1;
    }
    return v;
}
std::string Join(const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& x : v) s += (s.empty() ? "" : ",") + x;
    return s;
}
/* Switched on by the player: not in mods.off (it may still do nothing: all mods off, or nothing in it). */
bool Wanted(const XsgMod& m) {
    static std::vector<std::string> off;
    static unsigned of = ~0u;
    if (of != xsgcfg::Version()) of = xsgcfg::Version(), off = Names("mods.off");
    for (const std::string& x : off)
        if (!strcasecmp(x.c_str(), m.id)) return false;
    return true;
}
void Want(const XsgMod& m, bool on) {
    std::vector<std::string> off;
    for (const std::string& x : Names("mods.off"))
        if (strcasecmp(x.c_str(), m.id)) off.push_back(x);
    if (!on) off.push_back(m.id);
    xsgcfg::Set("mods.off", Join(off));
    Changed();
}
/* Mod i changes places with the next one. */
void Swap(size_t i) {
    std::vector<std::string> ids;
    for (const XsgMod& m : g_mods) ids.push_back(m.id);
    std::swap(ids[i], ids[i + 1]);
    xsgcfg::Set("mods.order", Join(ids));
    Changed();
}
void LookAgain() {
    xsgcfg::Set("mods.scan", std::to_string(std::atoi(xsgcfg::Get("mods.scan").c_str()) + 1));
    Changed();
    char b[64];
    TFN(b, sizeof b, long(g_mods.size()), "Found %d mod.", "Found %d mods.", int(g_mods.size()));
    Toast(b, false);
}
std::string Folder() {
    char d[1024];
    return xsg_mods_data_dir(d, sizeof d) ? std::string(d) + "/mods" : std::string();
}
void OpenFolder() {
    const std::string dir = Folder();
    if (dir.empty()) { Toast(_("The system names no folder for the game's data."), true); return; }
    for (size_t i = 1; i <= dir.size(); ++i)
        if (i == dir.size() || dir[i] == '/') mkdir(dir.substr(0, i).c_str(), 0755);
    // a headless run (the tests) has no desktop of its own: a file manager would open on the player's
    if (xsgcfg::GetBool("debug.headless")) { Toast(dir.c_str(), false); return; }
#ifdef XSG_GPU_SDL
    std::string url = dir[0] == '/' ? "file://" : "file:///";
    for (const char c : dir) {
        if (c == ' ' || c == '%' || c == '#' || c == '?') {
            char b[4];
            std::snprintf(b, sizeof b, "%%%02X", unsigned(c));
            url += b;
        } else url += c;
    }
    if (!SDL_OpenURL(url.c_str())) Toast(dir.c_str(), false);
#endif
}

void Items() {
    g_items.clear();
    g_items.push_back({kItHead, -1, _("Mods"), kRowH});
    g_items.push_back({kItAll, -1, _("Use mods"), kRowH});
    g_items.push_back({kItHead, -1, _("Order: a mod above wins over those below it"), kRowH});
    for (size_t i = 0; i < g_mods.size(); ++i) g_items.push_back({kItMod, int(i), g_mods[i].name, kModH});
    if (g_mods.empty()) g_items.push_back({kItNone, -1, "", kNoneH});
    g_items.push_back({kItHead, -1, _("Folder"), kRowH});
    g_items.push_back({kItOpen, -1, _("Open the mods folder"), kRowH});
    g_items.push_back({kItScan, -1, _("Look for new mods"), kRowH});
}
bool Pick(int i) {
    if (i < 0 || i >= int(g_items.size())) return false;
    const ItemKind k = g_items[size_t(i)].kind;
    return k != kItHead && k != kItNone;
}

void Activate(const Item& it) {
    Sfx(PM_SFX_OK);
    switch (it.kind) {
    case kItAll: xsgcfg::Set("mods.enabled", AllOn() ? "0" : "1"); Changed(); break;
    case kItMod: Want(g_mods[size_t(it.mod)], !Wanted(g_mods[size_t(it.mod)])); break;
    case kItOpen: OpenFolder(); break;
    case kItScan: LookAgain(); break;
    default: break;
    }
}

/* The on / off switch, as System's (page_system.cpp Control). */
void Switch(const R& q, uint64_t key, bool on, Look l, bool can) {
    const bool focus = l == kFocus;
    const float t = Ease(key, on ? 1.0f : 0.0f, 24);
    const R sw{q.r() - 56, q.cy() - 14, 56, 28};
    Round(sw, focus ? Mix(Fade(c::kInk, 0.25f), c::kInk, t) : Mix(IM_COL32(255, 255, 255, 34), can ? c::kGold : c::kText3, t), 14);
    Disc(sw.x + 14 + 28 * t, sw.cy(), 10, focus ? Mix(c::kInk, c::kGold, t) : Mix(c::kText2, c::kInk, t));
    Text(kRow, sw.x - 16, q.cy(), on ? InkOf(l == kCurrent ? kPlain : l, can) : Ink2Of(l, can), on ? _("On") : _("Off"), kRt);
}

/* What a click on one of its controls did: 0 nothing, 2 the switch, -1 / +1 it moved up / down. */
int ModRow(const R& q, size_t i, Look look, bool over) {
    const XsgMod& m = g_mods[i];
    const bool can = AllOn() && m.kinds, chosen = look == kFocus || look == kCurrent;
    const ImU32 ink = InkOf(look == kCurrent ? kPlain : look, can), ink2 = Ink2Of(look, can);
    Slab(q, look);
    char num[16];
    std::snprintf(num, sizeof num, "%d", int(i) + 1);
    Text(kNum, q.x + 34, q.cy(), ink2, num, kC);
    const R sw{q.r() - 44 - 150, q.y, 150, q.h};
    Switch(sw, Key(m.id, 1), Wanted(m), look, can);
    int used = 0;
    float right = sw.x - 24;
    // up and down for the mouse, on the chosen one and the one under it
    const float show = Ease(Key(m.id, 2), (chosen || over) && g_mods.size() > 1 ? 1.0f : 0.0f, 26);
    if (show > 0.02f) {
        const float keep = ui.a;
        ui.a *= show;
        for (int d = 1; d >= 0; --d) {   // down at the right, up left of it
            const bool ok = d ? i + 1 < g_mods.size() : i > 0;
            const R b{right - 44, q.cy() - 22, 44, 44};
            const bool hot = ok && Over(b);
            if (hot) Round(b.in(3), look == kFocus ? Fade(c::kInk, 0.18f) : IM_COL32(255, 255, 255, 30), 8);
            Icon(kIcoS, d ? ic::kCaretDown : ic::kCaretUp, b.cx(), b.cy(), Fade(ink, ok ? 1.0f : 0.28f));
            if (ok && Clicked(b)) Swap(d ? i : i - 1), used = d ? 1 : -1, Sfx(PM_SFX_MOVE);
            right -= 46;
        }
        ui.a = keep;
    }
    right -= 8;
    if (m.problem[0]) Icon(kIcoS, ic::kWarning, right - 13, q.cy(), look == kFocus ? ink : c::kWarn), right -= 38;
    const float x = q.x + 66, w = right - x;
    Text(kRowB, x, q.y + 29, ink, m.name, kL, w);
    // what it is and what it has, small, under the name
    std::string by = m.version[0] ? std::string(m.version) : std::string();
    if (m.author[0]) by += (by.empty() ? TS("by %s", m.author) : TS(" \xc2\xb7 by %s", m.author));
    float cx = x;
    if (!by.empty()) cx += Text(kLabel, cx, q.y + 59, ink2, by.c_str(), kL, w * 0.5f) + 18;
    for (int k = 0; k < XSG_MOD_KINDS && cx < right - 60; ++k) {
        if (!m.files[k]) continue;
        IconAt(kKinds[k].icon, cx + 9, q.y + 59, 20, ink2);
        cx += 22;
        char n[16];
        std::snprintf(n, sizeof n, "%d", m.files[k]);
        cx += Text(kLabel, cx, q.y + 59, ink2, n) + 16;
    }
    if (!used && Clicked(sw.in(-6, 4))) Want(m, !Wanted(m)), used = 2, Sfx(PM_SFX_OK);
    return used;
}

/* ------------------------------------------------------------- beside it */
/* A folder, broken after a '/' where a line is full (it has no spaces for Para to break at). */
void Path(R& in, const char* path) {
    std::string line, part;
    in.top(8);
    const auto put = [&](bool last) {
        if (!line.empty() && TextW(kMicro, (line + part).c_str()) > in.w) {
            Text(kMicro, in.x, in.y + LineH(kMicro) * 0.5f, c::kText3, line.c_str(), kL, in.w);
            in.top(LineH(kMicro));
            line.clear();
        }
        line += part;
        part.clear();
        if (last) Text(kMicro, in.x, in.y + LineH(kMicro) * 0.5f, c::kText3, line.c_str(), kL, in.w), in.top(LineH(kMicro));
    };
    for (const char* p = path; *p; ++p) {
        part += *p;
        if (*p == '/') put(false);
    }
    put(true);
}
void Detail(R r, const Item& it) {
    Panel(r);
    R in = r.in(28, 28);
    const char* id = it.kind == kItMod ? g_mods[size_t(it.mod)].id : it.name;
    const float come = In(Key("mods-detail", int(it.kind), int(Key(id) & 0x7fffffff)), 0.16f), keep = ui.a;
    ui.a *= come;
    in.x += (1 - come) * 14;
    const auto note = [&](const char* icon, const char* s, ImU32 col) {
        Icon(kIcoS, icon, in.x + 13, in.y + 15, col);
        in.top(std::max(30.0f, Para(kBody, in.x + 36, in.y, in.w - 36, col == c::kWarn ? c::kWarn : c::kText2, s, 5)) + 12);
    };
    const char* const later = _("Files and texts change where the game next loads them: in the next room, scene or battle.");
    switch (it.kind) {
    case kItAll:
        in.top(Para(kHead, in.x, in.y, in.w, c::kText, it.name, 2) + 14);
        in.top(Para(kBody, in.x, in.y, in.w, c::kText2,
                    _("Mods change the game's files, texts, textures, fonts, sounds, films and models without changing your disc image. Off, the game is "
                    "as it was on the disc."), 8) + 20);
        note(ic::kArrowsClockwise, later, c::kText3);
        break;
    case kItOpen: {
        in.top(Para(kHead, in.x, in.y, in.w, c::kText, it.name, 2) + 14);
        in.top(Para(kBody, in.x, in.y, in.w, c::kText2,
                    _("Opens it in your file manager. Each mod is a folder of its own in it, with a mod.ini; the guide for making "
                    "them is MODS.md, beside the game."), 8) + 20);
        const std::string dir = Folder();
        if (!dir.empty()) Path(in, dir.c_str());
        break;
    }
    case kItScan:
        in.top(Para(kHead, in.x, in.y, in.w, c::kText, it.name, 2) + 14);
        in.top(Para(kBody, in.x, in.y, in.w, c::kText2,
                    _("Looks through the mods folders again, for mods added, taken away or changed while the game runs."), 8) + 20);
        break;
    case kItMod: {
        const XsgMod& m = g_mods[size_t(it.mod)];
        in.top(Para(kHead, in.x, in.y, in.w, c::kText, m.name, 2) + 8);
        std::string by = m.version[0] ? TS("Version %s", m.version) : std::string();
        if (m.author[0]) by += (by.empty() ? TS("By %s", m.author) : TS(" \xc2\xb7 by %s", m.author));
        if (!by.empty()) in.top(Para(kLabel, in.x, in.y, in.w, c::kText2, by.c_str(), 2) + 14);
        if (m.description[0]) in.top(Para(kBody, in.x, in.y, in.w, c::kText2, m.description, 8) + 20);
        bool any = false;
        for (int k = 0; k < XSG_MOD_KINDS; ++k) {
            if (!m.files[k]) continue;
            if (!any) Heading(in.x, in.y + 12, _("What it has"), in.w), in.top(34), any = true;
            char b[64];
            TFN(b, sizeof b, m.files[k], kKinds[k].one, kKinds[k].many, m.files[k]);
            const R q = in.top(34, 4);
            Icon(kIcoS, kKinds[k].icon, q.x + 13, q.cy(), c::kText2);
            Text(kLabel, q.x + 36, q.cy(), c::kText3, _(kKinds[k].name));
            Text(kBody, q.r(), q.cy(), c::kText, b, kRt, q.w - 150);
        }
        if (any) in.top(12);
        if (!AllOn()) note(ic::kInfo, _("All mods are off: Use mods, above."), c::kText2);
        else if (!Wanted(m)) note(ic::kInfo, _("Switched off."), c::kText2);
        if (m.hidden && m.on) {
            char b[160];
            TFN(b, sizeof b, m.hidden, "%d of its files is in a mod above it too; that one's is used.",
                "%d of its files are in mods above it too; theirs are used.", m.hidden);
            note(ic::kInfo, b, c::kText2);
        }
        for (const char* p = m.problem; *p;) {   // one per line
            const char* e = std::strchr(p, '\n');
            const std::string one(p, e ? size_t(e - p) : std::strlen(p));
            note(ic::kWarning, one.c_str(), c::kWarn);
            p = e ? e + 1 : p + one.size();
        }
        if (m.on && (m.files[0] || m.files[1])) note(ic::kArrowsClockwise, later, c::kText3);
        Path(in, m.dir);
        break;
    }
    default: break;
    }
    ui.a = keep;
}

/* ------------------------------------------------------------- fonts/ */
/* Read when the mods change, not each time the atlas is made (that is again for every window height). */
struct FontFile { std::string path; std::vector<unsigned char> data; };
std::vector<FontFile> g_fonts;
unsigned g_fonts_of;

void AddFontFile(void* ctx, const char* rel, const char* path) {
    const size_t n = std::strlen(rel);
    if (n < 4 || (strcasecmp(rel + n - 4, ".ttf") && strcasecmp(rel + n - 4, ".otf"))) return;
    static_cast<std::vector<std::string>*>(ctx)->push_back(path);
}
/* A TrueType or OpenType font of at most 32 MB that stb_truetype can read without going outside it (font_check.cpp). */
bool ReadFont(const std::string& path, std::vector<unsigned char>* out) {
    FILE* f = xsg_mods_fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out->resize(n > 12 && n < (32 << 20) ? size_t(n) : 0);
    const bool ok = !out->empty() && std::fread(out->data(), 1, out->size(), f) == out->size();
    std::fclose(f);
    return ok && xsg_font_usable(out->data(), out->size());
}

}  // namespace

bool ModFontsChanged() {
    const unsigned gen = xsg_mods_gen();
    if (gen == g_fonts_of) return false;
    g_fonts_of = gen;
    std::vector<std::string> paths;
    xsg_mods_each(XSG_MOD_FONTS, AddFontFile, &paths);
    if (paths.empty() && g_fonts.empty()) return false;   // without fonts a change of mods does not make the atlas again
    g_fonts.clear();
    for (const std::string& p : paths) {
        FontFile f{p, {}};
        if (ReadFont(p, &f.data)) g_fonts.push_back(std::move(f));
        else std::fprintf(stderr, "[mods] %s is not a font that can be used (TrueType or OpenType, under 32 MB, whole and undamaged)\n", p.c_str());
    }
    return true;
}

void AddModFonts(ImFontAtlas* atlas, float size, const ImFontConfig& base) {
    // What a translation may need beyond Barlow's Latin-1: Latin Extended, Greek, Cyrillic, Vietnamese, punctuation,
    // currency.  Not CJK: its thousands of letters at every size would not fit the atlas.
    static const ImWchar kMore[] = {0x0100, 0x024F, 0x0370, 0x03FF, 0x0400, 0x052F, 0x1E00, 0x1EFF, 0x2000, 0x206F, 0x20A0, 0x20CF, 0};
    ImFontConfig cfg = base;
    cfg.MergeMode = true;
    cfg.FontDataOwnedByAtlas = false;
    for (FontFile& f : g_fonts) {
        atlas->AddFontFromMemoryTTF(f.data.data(), int(f.data.size()), size, &cfg, kMore);
        if (const ImWchar* lang = LangGlyphs()) atlas->AddFontFromMemoryTTF(f.data.data(), int(f.data.size()), size, &cfg, lang);   // CJK too
    }
}

void ModsPane(const R& area, const R& detail, bool& focus) {
    if (Entered()) g_moving = false;
    Load();
    Items();
    const int n = int(g_items.size());
    g_sel = std::clamp(g_sel, 0, n - 1);
    if (!Pick(g_sel)) for (g_sel = 0; g_sel < n - 1 && !Pick(g_sel); ++g_sel) {}
    if (!focus) g_moving = false;
    bool keep = false;
    if (focus) {
        const Item& it = g_items[size_t(g_sel)];
        if (g_moving) {
            const size_t i = size_t(it.mod);
            if (Hit(kUp) && i > 0) Swap(i - 1), --g_sel, keep = true, Sfx(PM_SFX_MOVE);
            else if (Hit(kDown) && i + 1 < g_mods.size()) Swap(i), ++g_sel, keep = true, Sfx(PM_SFX_MOVE);
            if (Hit(kOk) || Hit(kAlt) || Back() || ui.nav.click) g_moving = false, Eat(), Sfx(PM_SFX_OK);
            Hint(kOk, _("Put it here"));
        } else {
            const int was = g_sel;
            for (int d : {Hit(kUp) ? -1 : 0, Hit(kDown) ? 1 : 0})
                if (d) do g_sel = (g_sel + d + n) % n; while (!Pick(g_sel));
            if (g_sel != was) Sfx(PM_SFX_MOVE), keep = true;
            const Item& at = g_items[size_t(g_sel)];
            const int dir = Hit(kLeft) ? -1 : Hit(kRight) ? 1 : 0;
            if (dir && at.kind == kItAll && AllOn() != (dir > 0)) xsgcfg::Set("mods.enabled", dir > 0 ? "1" : "0"), Changed(), Sfx(PM_SFX_MOVE);
            if (dir && at.kind == kItMod && Wanted(g_mods[size_t(at.mod)]) != (dir > 0)) Want(g_mods[size_t(at.mod)], dir > 0), Sfx(PM_SFX_MOVE);
            if (Hit(kOk)) Activate(at);
            if (at.kind == kItMod) {
                Hint(kOk, Wanted(g_mods[size_t(at.mod)]) ? _("Switch off") : _("Switch on"));
                if (g_mods.size() > 1) {
                    Hint(kAlt, _("Move"));
                    if (Hit(kAlt)) g_moving = true, Sfx(PM_SFX_OK);
                }
            } else Hint(kOk, at.kind == kItAll ? _("Change") : _("Select"));
        }
    }
    if (!g_moving) {
        Hint(kAlt2, _("Look for new mods"));
        if (Hit(kAlt2)) LookAgain(), Sfx(PM_SFX_OK);
    }

    // where each one is: the chosen one in sight, its heading too
    float total = 0, at = 0, above = 0;
    for (int i = 0; i < n; ++i) {
        if (i == g_sel) at = total, above = i > 0 && !Pick(i - 1) ? g_items[size_t(i - 1)].h : 0;
        total += g_items[size_t(i)].h;
    }
    List& l = g_list;
    if (Over(area) && ui.nav.wheel != 0) l.target -= ui.nav.wheel * kRowH * 3;
    if (keep || Entered()) {
        const float h = g_items[size_t(g_sel)].h;
        if (at - above - kRowH * 0.5f < l.target) l.target = at - above;
        if (at + h + kRowH * 0.5f > l.target + area.h) l.target = at + h + kRowH * 0.5f - area.h;
    }
    const float room = std::max(0.0f, total - area.h);
    l.target = std::clamp(l.target, 0.0f, room);
    l.scroll += (l.target - l.scroll) * Follow(26);
    if (std::fabs(l.target - l.scroll) < 0.5f) l.scroll = l.target;
    l.scroll = std::clamp(l.scroll, 0.0f, room);

    PushClip({area.x - 2, area.y - 1, area.w + 4, area.h + 2});
    ListFrame(l);
    const float opaque = ui.a, w = area.w - (room > 0 ? 18 : 0);
    float y = 0;
    int shown = 0;
    for (int i = 0; i < n; ++i) {
        const Item& it = g_items[size_t(i)];
        const float top = it.kind == kItMod ? Ease(Key(g_mods[size_t(it.mod)].id, 3), y, 22) : y;   // a moved mod slides there
        y += it.h;
        R q{area.x, area.y + top - l.scroll, w, it.h};
        if (q.b() <= area.y) continue;
        if (q.y >= area.b()) break;
        ui.a = opaque * ListIn(l, shown++, &q);
        if (it.kind == kItHead) { Heading(q.x + 16, q.b() - 19, it.name, q.w - 32); continue; }
        if (it.kind == kItNone) {
            Empty(q, ic::kPackage, _("No mods yet. Put them in the mods folder, then look for new mods."));
            continue;
        }
        const R hot = q.in(0, 2);
        const bool over = area.has(ui.nav.mouse) && Over(hot) && !l.dragging;
        const bool lifted = g_moving && i == g_sel;
        const Look look = i == g_sel ? (focus ? kFocus : kCurrent) : over ? kHover : kPlain;
        int used = 0;
        if (it.kind == kItMod) {
            if (lifted) Fill({hot.x - 6, hot.y - 3, hot.w + 12, hot.h + 6}, Fade(c::kGold, 0.22f), 12);
            used = ModRow(hot, size_t(it.mod), look, over);
        } else {
            Slab(hot, look);
            Text(kRow, q.x + 16, q.cy(), InkOf(look == kCurrent ? kPlain : look), it.name, kL, q.w - 260);
            if (it.kind == kItAll) Switch({q.r() - 44 - 150, q.y, 150, q.h}, Key("mods.enabled"), AllOn(), look, true);
            else Icon(kIcoS, ic::kCaretRight, q.r() - 23 - 12 * (1 - Ease(Key(it.name, 6), look == kFocus ? 1.0f : 0.0f, 22)), q.cy(), Ink2Of(look));
        }
        if (used) g_sel = i + (used == 2 ? 0 : used), focus = true;
        else if (over && ui.nav.click && !g_moving) {   // a click chooses; on the chosen one, or on its switch, it acts
            const bool chosen = focus && i == g_sel;
            const bool on_switch = (it.kind == kItAll) && ui.nav.mouse.x >= q.r() - 44 - 150;
            g_sel = i, focus = true;
            if (chosen || on_switch || it.kind == kItOpen || it.kind == kItScan) Activate(it);
            else Sfx(PM_SFX_MOVE);
        }
    }
    ui.a = opaque;
    PopClip();
    ListScrollbar(l, area, 1, int(std::ceil(total)));
    if (Pick(g_sel)) Detail(detail, g_items[size_t(g_sel)]);
}

}  // namespace pcui
