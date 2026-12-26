/* The native PC UI: Saves.  One list, newest first, for the menu's tab, a save point, a story break and the title's
 * Continue; what can be done with a save depends on which of them it is (PmSave.context).  The files, their rules
 * and the writing are the game's (port/runtime/pcmenu/pm_save.c). */
#include "aloud.h"
#include "app.h"
#include "file_dialog.h"
#include "../menu/cfg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <vector>

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

namespace pcui {
namespace {

enum Do { kNew, kLoad, kLoadDoor, kOver, kRename, kDelete, kExport, kNewPlus, kMixList };
struct Action { Do id; const char* label; const char* icon; bool can; };

List g_list;
int g_id;                       // the save chosen, 0: the "New save" row; the selection follows it when the list changes
int g_gen = -1;                 // the list g_list.sel is about
int g_act = -1;                 // the button that has the focus; -1: it is on the list
bool g_saved;                   // since this opened

/* What was dropped on the window or picked in a file dialog, one import at a time */
std::deque<std::string> g_files;
bool g_importing;

const PmSave& Sv() { return S().save; }
bool Title() { return Sv().context == PM_SAVE_CTX_TITLE; }
bool Break() { return Sv().context == PM_SAVE_CTX_BREAK; }
bool Paused() { return Sv().context == PM_SAVE_CTX_PAUSE; }    // the pause page's Load (page_pause.cpp): only loading
bool Ours(const PmSaveEntry& e) { return !(e.flags & PM_SAVEF_NEWER) && (e.kind == PM_SAVE_MANUAL || (e.flags & PM_SAVEF_DAMAGED && !e.kind)); }

/* ------------------------------------------------------------- words */
std::string Where(const char* area, const char* place) {   // "Port, Dock Colony"
    if (*place && *area) return TS("%s, %s", place, area);
    return *place ? place : *area ? area : _("Unknown location");
}
std::string Name(const PmSaveEntry& e) {
    if (e.name[0]) return e.name;
    if (!e.kind) {              // nothing in the file can be read: its name is all there is
        std::string f = e.file;
        return f.substr(0, f.rfind('.'));
    }
    return Where(e.area, e.place);
}
const char* Kind(const PmSaveEntry& e) {
    return e.flags & PM_SAVEF_CLEAR      ? _("Clear data")
           : e.flags & PM_SAVEF_SCENE    ? _("Scene start")
           : e.kind == PM_SAVE_AUTO      ? _("Autosave")
           : e.kind == PM_SAVE_QUICKSAVE ? _("Quicksave")
           : e.flags & PM_SAVEF_IMPORTED ? _("Imported")
           : e.kind == PM_SAVE_MANUAL    ? _("Manual save")
                                         : "";
}
const char* KindIcon(const PmSaveEntry& e) {
    return e.flags & (PM_SAVEF_DAMAGED | PM_SAVEF_NEWER) ? ic::kWarning
           : e.flags & PM_SAVEF_CLEAR                    ? ic::kFlag
           : e.kind == PM_SAVE_AUTO                      ? ic::kClockCounterClockwise
           : e.kind == PM_SAVE_QUICKSAVE                 ? ic::kLightning
           : e.flags & PM_SAVEF_IMPORTED                 ? ic::kDownloadSimple
                                                         : ic::kFloppyDisk;
}

long DayOf(int y, int m, int d) {   // days since some day (Howard Hinnant's days from civil)
    y -= m <= 2;
    const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return long(era) * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy;
}
}  // namespace

std::string SaveWhen(int year, int month, int day, int hour, int minute) {
    struct { int year, month, day, hour, minute; } e{year, month, day, hour, minute};
    const char* const kMonth[12] = {C_("month", "January"), C_("month", "February"), C_("month", "March"),     C_("month", "April"),
                                    C_("month", "May"),     C_("month", "June"),     C_("month", "July"),      C_("month", "August"),
                                    C_("month", "September"), C_("month", "October"), C_("month", "November"), C_("month", "December")};
    if (e.month < 1 || e.month > 12) return "";
    const std::time_t t = std::time(nullptr);
    const std::tm* now = std::localtime(&t);
    const long ago = now ? DayOf(now->tm_year + 1900, now->tm_mon + 1, now->tm_mday) - DayOf(e.year, e.month, e.day) : 999;
    char b[64];
    // TR: a save's time: hour, minute
    if (ago == 0) TF(b, sizeof b, "Today %d:%02d", e.hour, e.minute);
    // TR: a save's time: hour, minute
    else if (ago == 1) TF(b, sizeof b, "Yesterday %d:%02d", e.hour, e.minute);
    // TR: a save's date this year: day, month's name, hour, minute ("%2$s %1$d, %3$d:%4$02d" puts the month first)
    else if (now && now->tm_year + 1900 == e.year) TF(b, sizeof b, "%d %s %d:%02d", e.day, kMonth[e.month - 1], e.hour, e.minute);
    // TR: a save's date: day, month's name, year
    else TF(b, sizeof b, "%d %s %d", e.day, kMonth[e.month - 1], e.year);
    return b;
}

namespace {
std::string When(const PmSaveEntry& e) { return SaveWhen(e.year, e.month, e.day, e.hour, e.minute); }
std::string Played(int s) {
    char b[24];
    std::snprintf(b, sizeof b, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    return b;
}

/* ------------------------------------------------------------- what can be done */
void Choose(int id) { g_id = id, g_gen = -1; }

void Write(int over) {
    if (Waiting()) return;
    Cmd k{PM_SAVE_WRITE};
    k.arg[0] = over;
    Send(k, [](const PmReply& r) {
        if (r.code != PM_OK) return;
        g_saved = true;
        g_act = -1;
        Choose(r.val[0]);
        if (Break()) CloseMenu();   // on with the story; the game says "Saved."
        else Toast(_("Saved."), false);
    });
}

void Load(const PmSaveEntry& e, int resume) {
    if (!e.loadable) { Toast(e.note, true); return; }
    if (Waiting()) return;
    const int id = e.id;
    auto go = [id, resume] {
        Cmd k{PM_SAVE_LOAD};
        k.arg[0] = id, k.arg[1] = resume;
        // over the paused game the menu has to let go for the way back to the title (the camp menu closes by itself)
        Send(k, [](const PmReply& r) { if (r.code == PM_OK && Paused()) CloseMenu(); });
    };
    if (Title()) { go(); return; }
    AskYes(_("Load this save?"), TS("%s. %s.\nEverything since your last save is lost.", Name(e).c_str(), When(e).c_str()), _("Load"), go);
}

/* The path goes in pieces (PmCmd.text is short), cut between characters. */
void Import(const std::string& path) {
    if (path.size() >= PM_SAVE_DIR) { Toast(_("That path is too long."), true); return; }
    g_importing = true;
    size_t at = 0;
    do {
        size_t n = std::min(path.size() - at, size_t(PM_NAME - 1));
        while (at + n < path.size() && n && (static_cast<unsigned char>(path[at + n]) & 0xc0) == 0x80) --n;
        const std::string part = path.substr(at, n);
        Cmd k{PM_SAVE_PATH};
        k.arg[0] = int(at);
        k.text = part.c_str();
        Send(k);
        at += n;
    } while (at < path.size());
    Send(Cmd{PM_SAVE_IMPORT}, [](const PmReply& r) {
        g_importing = false;
        if (r.code != PM_OK) return;
        if (r.val[3]) Choose(r.val[3]);
        Toast(r.msg, false);
    });
}

void AskImport() {
    AskChoice(_("Import PS2 saves"), {_("Choose a memory card or save file"), _("Choose a folder (PCSX2 folder card)"), _("Scan the import folder")}, [](int i) {
        if (i == 2) { Import(""); return; }
        AskFile(i ? FileAsk::kFolder : FileAsk::kOpen, {{_("PS2 memory cards and saves"), "ps2;mcd;mc2;mcr;bin;vmc;vme;psu;max;psv;sps;xps;xsgsave"}, {_("All files"), "*"}}, "",
                [](const std::string& path, const std::string& error) {
                    if (!error.empty()) Toast(_("The file dialog could not open. Drop the file on this window instead."), true);
                    if (!path.empty()) g_files.push_back(path);
                });
    });
}

void Imports() {
    if (g_importing || g_files.empty()) return;
    const std::string path = std::move(g_files.front());
    g_files.pop_front();
    Import(path);
}

void OpenFolder() {
    // a headless run (the tests) has no desktop of its own: a file manager would open on the player's
    if (xsgcfg::GetBool("debug.headless")) { Toast(Sv().dir, false); return; }
#ifdef XSG_GPU_SDL
    std::string url = Sv().dir[0] == '/' ? "file://" : "file:///";
    for (const char* p = Sv().dir; *p; ++p) {
        if (*p == ' ' || *p == '%' || *p == '#' || *p == '?') {
            char b[4];
            std::snprintf(b, sizeof b, "%%%02X", unsigned(*p));
            url += b;
        } else url += *p;
    }
    if (!SDL_OpenURL(url.c_str())) Toast(Sv().dir, false);
#endif
}

std::vector<Action> Actions(const PmSaveEntry* e) {
    std::vector<Action> a;
    const PmSave& s = Sv();
    const bool sound = e && !(e->flags & PM_SAVEF_NEWER) && (!(e->flags & PM_SAVEF_DAMAGED) || e->flags & PM_SAVEF_BACKUP);
    if (!e) return {{kNew, N_("Save"), ic::kFloppyDisk, s.can_write != 0}};
    if (Paused()) {
        a.push_back({kLoad, N_("Load"), ic::kPlay, e->loadable != 0});
        if (e->can_entrance && e->resume == PM_RESUME_EXACT && e->loadable)
            a.push_back({kLoadDoor, N_("Load at room entrance"), ic::kSignOut, true});
        return a;
    }
    const Action over{kOver, N_("Overwrite"), ic::kFloppyDisk, s.can_write != 0};
    const bool can_over = !Title() && Ours(*e);
    if (can_over && s.context != PM_SAVE_CTX_NONE) a.push_back(over);
    if (Title() && e->flags & PM_SAVEF_CLEAR && e->kind) a.push_back({kNewPlus, N_("New Game+"), ic::kArrowsClockwise, true});
    if (!Break()) {
        a.push_back({kLoad, N_("Load"), ic::kPlay, e->loadable != 0});
        if (e->can_entrance && e->resume == PM_RESUME_EXACT && e->loadable)
            a.push_back({kLoadDoor, N_("Load at room entrance"), ic::kSignOut, true});
    }
    if (can_over && s.context == PM_SAVE_CTX_NONE) a.push_back(over);
    a.push_back({kRename, N_("Rename"), ic::kPencilSimple, sound && !(e->flags & PM_SAVEF_DAMAGED)});
    a.push_back({kExport, N_("Export for PS2"), ic::kUploadSimple, sound});
    // the camp menu's and a save point's: the names are the running game's, and only those take the randomizer page's commands (pm_core.c)
    if (e->mix && (Sv().context == PM_SAVE_CTX_NONE || Sv().context == PM_SAVE_CTX_POINT)) a.push_back({kMixList, N_("Write the randomizer's list"), ic::kListBullets, true});
    a.push_back({kDelete, N_("Delete"), ic::kTrash, true});
    return a;
}

void Act(const Action& a, const PmSaveEntry* e) {
    if (!a.can) {
        Toast(a.id == kNew || a.id == kOver ? Sv().why_write : e && e->note[0] ? e->note : _("Not available for this save."), true);
        return;
    }
    switch (a.id) {
    case kNew: Write(0); break;
    case kLoad: Load(*e, PM_RESUME_DEFAULT); break;
    case kNewPlus: {           // the list closes, the new game's screen opens
        Cmd k{PM_NEWGAME_OFFER};
        k.arg[0] = e->id;
        Send(k);
        break;
    }
    case kLoadDoor: Load(*e, PM_RESUME_ENTRANCE); break;
    case kOver: {
        const int id = e->id;
        AskYes(_("Overwrite this save?"), TS("%s. %s.\nIts last version is kept next to it as a .bak file.", Name(*e).c_str(), When(*e).c_str()), _("Overwrite"),
               [id] { Write(id); });
        break;
    }
    case kRename: {
        const int id = e->id;
        AskText(_("Rename save"), e->name, PM_NAME - 1, [id](const std::string& name) {
            Cmd k{PM_SAVE_RENAME};
            k.arg[0] = id;
            k.text = name.c_str();
            Send(k);
        });
        break;
    }
    case kDelete: {
        Cmd k{PM_SAVE_DELETE};
        k.arg[0] = e->id;
        Send(k, [](const PmReply& r) {
            if (r.code != PM_OK) return;
            Toast(_("Deleted."), false);
            g_act = -1;
            const int i = g_list.sel - (Title() ? 0 : 1);    // the one that took its place
            g_id = i >= 0 && i < Sv().n ? Sv().entries[i].id : Sv().n && i > 0 ? Sv().entries[Sv().n - 1].id : 0;
            g_gen = -1;
        });
        break;
    }
    case kMixList: {
        AskYes(_("Write the randomizer's list?"), _("A text file beside the saves says what every container, shop and enemy has in this seed's game, "
               "the ones not found yet too."), _("Write it"), [seed = e->mix_seed, what = e->mix] {
            Cmd k{PM_MIX_LIST};
            k.arg[0] = int(seed), k.arg[1] = what;
            Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK), Toast(r.msg, false); });
        });
        break;
    }
    case kExport: {
        AskChoice(_("Export for PS2"), {_("This save, as a .psu file"), _("All saves, as a memory card (.ps2)")}, [id = e->id](int i) {
            Cmd k{i ? PM_SAVE_EXPORT_CARD : PM_SAVE_EXPORT};
            k.arg[0] = id;
            Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK), Toast(r.msg, false); });
        });
        break;
    }
    }
}

/* ------------------------------------------------------------- drawing */
/* A picture, filling the rectangle */
void Fit(const Picture& p, const R& r, float cut) {
    if (!p.tex) return;
    const float part = (r.w / r.h) / (p.w * 112 == p.h * 128 ? 4.0f / 3 : p.w / p.h);   // the PS2's 128 x 112 is a 4:3 picture
    const ImVec2 a{part < 1 ? (1 - part) / 2 : 0, part > 1 ? (1 - 1 / part) / 2 : 0};
    Image(p.tex, r, a, {1 - a.x, 1 - a.y}, IM_COL32_WHITE, cut);
}
void Shot(const PmSaveEntry& e, const R& r, bool small, float cut = 0) {
    Fill(r, c::kWell, cut);
    if (e.flags & PM_SAVEF_CLEAR && e.party_n) { PartyShot(r, e.party, e.party_n); return; }
    if (e.thumb_format != PM_THUMB_RGB8) {
        Icon(r.h > 200 ? kIcoL : kIcoM, e.flags & (PM_SAVEF_DAMAGED | PM_SAVEF_NEWER) ? ic::kWarning : ic::kImage, r.cx(), r.cy(), c::kText3);
        return;
    }
    const uint64_t key = Key("save", e.id, int(e.time_lo)) ^ Key(e.thumb_file, e.thumb_offset, small);
    Fit(SavePicture(key, std::string(Sv().dir) + "/" + e.thumb_file, e.thumb_offset, e.thumb_w, e.thumb_h, small), r, cut);
}

/* The party as small faces, each with its level beside it */
void Levels(float x, float cy, float w, const PmSaveMember* m, int n, ImU32 ink) {
    const float size = 30, step = std::min(76.0f, w / 6);
    const AloudHush hush;      // bare levels, without the faces' names, would only be a row of numbers read aloud
    for (int i = 0; i < n && i < 6; ++i) {
        const R f{x + float(i) * step, cy - size / 2, size, size};
        Fill(f, c::kWell);
        Face(m[i].id, f);
        char lv[8];
        std::snprintf(lv, sizeof lv, "%d", m[i].level);
        Text(kLabel, f.r() + 6, cy + 1, ink, lv);
    }
}

/* One row: the picture, then the name, what it is, the party; on the right when, and the time played */
void Row(const R& r, const PmSaveEntry* e, Look l) {
    const PmSave& s = Sv();
    const R q = r.in(0, 3);
    if (l == kPlain) Fill(q, Fade(c::kRaised, 0.35f), 12);
    Slab(q, l, 12);
    const float ph = q.h - 14;
    const R pic{q.x + 7, q.y + 7, std::floor(ph * 16 / 9), ph};
    const float x = pic.r() + 18, right = q.r() - 24, y1 = q.y + Step(kRowB, kRowB, 23), y2 = y1 + Step(kRowB, kLabel, 28), y3 = q.b() - 24;
    const ImU32 ink2 = Ink2Of(l);
    if (!e) {
        Fill(pic, l == kFocus ? Fade(c::kInk, 0.14f) : c::kWell);
        Icon(kIcoM, ic::kPlus, pic.cx(), pic.cy(), l == kFocus ? c::kInk : s.can_write ? c::kGold : c::kText3);
        const std::string played = Played(s.here_play_seconds);
        Text(kRowB, x, y1, InkOf(l, s.can_write != 0), _("New save"));
        if (!s.can_write) { Para(kLabel, x, y2 - 14, right - x, ink2, s.why_write, 2); return; }
        const float w = Text(kLabel, right, y1, ink2, played.c_str(), kRt);
        Icon(kIcoS, ic::kClock, right - w - 18, y1, ink2);
        Text(kLabel, x, y2, ink2, Where(s.here_area, s.here_place).c_str(), kL, right - x);
        Levels(x, y3, right - x, s.here_party, s.here_party_n, ink2);
        return;
    }
    Shot(*e, pic, true);
    if (e->id == s.last_id) Chip(pic.x, pic.y, _("Current game"), c::kGold, c::kInk);
    const bool bad = (e->flags & (PM_SAVEF_DAMAGED | PM_SAVEF_NEWER)) != 0;
    const float ww = Text(kLabel, right, y1, ink2, When(*e).c_str(), kRt);
    Text(kRowB, x, y1, InkOf(l, e->loadable || Break()), Name(*e).c_str(), kL, right - ww - 24 - x);
    const ImU32 mark = l == kFocus ? c::kInk : bad ? c::kWarn : e->kind == PM_SAVE_MANUAL ? c::kText2 : c::kGold;
    Icon(kIcoS, KindIcon(*e), x + 12, y2, mark);
    float room = right - x - 34, at = right;
    if (e->kind) {
        const std::string played = Played(e->play_seconds);
        const float w = Text(kLabel, right, y2, ink2, played.c_str(), kRt);
        Icon(kIcoS, ic::kClock, right - w - 18, y2, ink2);
        room -= w + 56;
        at -= w + 44;
    }
    if (e->flags & PM_SAVEF_CHEATS) {
        const float w = Text(kLabel, at, y2, ink2, _("Cheats"), kRt);
        Icon(kIcoS, ic::kMagicWand, at - w - 18, y2, ink2);
        room -= w + 44;
        at -= w + 44;
    }
    if (e->round > 1) {
        const std::string r = TS("New Game+ %d", e->round);
        const float w = Text(kLabel, at, y2, ink2, r.c_str(), kRt);
        Icon(kIcoS, ic::kArrowsClockwise, at - w - 18, y2, ink2);
        room -= w + 44;
        at -= w + 44;
    }
    if (e->mix) {      // a randomized game (xsg_mix.h): its seed is in the detail
        const float w = Text(kLabel, at, y2, ink2, _("Randomized"), kRt);
        Icon(kIcoS, ic::kSparkle, at - w - 18, y2, ink2);
        room -= w + 44;
    }
    std::string kind = e->flags & PM_SAVEF_NEWER ? _("Newer version") : e->flags & PM_SAVEF_DAMAGED ? _("Damaged") : Kind(*e);
    if (e->flags & PM_SAVEF_BACKUP) kind = TS("%s, its previous version is shown", kind.c_str());
    else if (e->name[0]) kind = TS("%s, %s", kind.c_str(), Where(e->area, e->place).c_str());
    Text(kLabel, x + 34, y2, bad && l != kFocus ? c::kWarn : ink2, kind.c_str(), kL, room);
    Levels(x, y3, right - x, e->party, e->party_n, ink2);
}

void Fact(R& in, const char* icon, const char* name, const std::string& value) {
    const R q = in.top(40);
    Icon(kIcoS, icon, q.x + 13, q.cy(), c::kText3);
    Text(kLabel, q.x + 38, q.cy(), c::kText2, name);
    Text(kNum, q.r(), q.cy(), c::kText, value.c_str(), kRt);
    Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
}

/* The chosen save, or what a new one will be; true: the button at *hit was pressed */
bool Detail(const R& r, const PmSaveEntry* e, const std::vector<Action>& act, int* hit) {
    const PmSave& s = Sv();
    Panel(r);
    R in = r;
    const R pic = in.top(std::floor(std::min(r.w * 9 / 16, r.h * 0.52f)));
    if (e) Shot(*e, pic, false);
    else {
        Fill(pic, c::kWell);
        const Picture p = Scene();
        if (p.tex) Fit(p, pic, 0);
        else Icon(kIcoL, ic::kFloppyDisk, pic.cx(), pic.cy(), c::kText3);
    }
    in = in.in(32, 26);
    const R col = in.right(std::floor(std::clamp(in.w * 0.42f, 272.0f, 350.0f)), 32);

    // ---- the buttons
    bool pressed = false;
    const float bh = std::min(52.0f, (col.h - 8 * float(act.size() - 1)) / float(act.size()));
    for (size_t i = 0; i < act.size(); ++i) {
        const R b{col.x, col.y + float(i) * (bh + 8), col.w, bh};
        const Look l = int(i) == g_act ? kFocus : Over(b) ? kHover : kPlain;
        if (g_act >= 0 && Clicked(b)) g_act = int(i);
        if (l != kFocus) Fill(b, c::kRaised, 9);
        Slab(b, l);
        Icon(kIcoS, act[i].icon, b.x + 28, b.cy(), InkOf(l, act[i].can));
        const float room = b.w - 66;
        Text(TextW(kRow, _(act[i].label)) > room ? kLabel : kRow, b.x + 54, b.cy(), InkOf(l, act[i].can), _(act[i].label), kL, room);
        if ((int(i) == g_act && Hit(kOk)) || Clicked(b)) *hit = int(i), pressed = true;
    }

    // ---- what it is
    const std::string head = e ? Name(*e) : Where(s.here_area, s.here_place);
    Text(kHead, in.x, in.y + 16, c::kText, head.c_str(), kL, in.w);
    std::string sub = e ? Kind(*e) : _("New save");
    if (e && e->round > 1) sub = TS("%s, New Game+ %d", sub.c_str(), e->round);
    if (e && e->flags & PM_SAVEF_CHEATS) sub = TS("%s, played with cheats", sub.c_str());
    if (e && e->mix) sub = TS("%s, randomized", sub.c_str());
    if (e && e->card_slot) sub = TS("%s, file %d", sub.c_str(), e->card_slot);
    if (e && !When(*e).empty()) sub = sub.empty() ? When(*e) : TS("%s. %s", sub.c_str(), When(*e).c_str());
    Text(kLabel, in.x, in.y + 50, c::kText2, sub.c_str(), kL, in.w);
    in.top(74);
    if (e && e->name[0]) {
        Icon(kIcoS, ic::kMapPin, in.x + 13, in.y + 10, c::kText3);
        Text(kLabel, in.x + 34, in.y + 10, c::kText2, Where(e->area, e->place).c_str(), kL, in.w - 34);
        in.top(32);
    }
    const PmSaveMember* m = e ? e->party : s.here_party;
    const int n = std::min(6, e ? e->party_n : s.here_party_n);
    if (n) {
        const float size = std::min(62.0f, (in.w - 5 * 8) / 6);
        for (int i = 0; i < n; ++i) {
            const R f{in.x + float(i) * (size + 8), in.y, size, size};
            Fill(f, c::kWell);
            Face(m[i].id, f);
            char lv[96];
            // TR: Lv is short for level, on a small face
            if (size > 50) TF(lv, sizeof lv, "Lv %d", m[i].level);
            if (size <= 50 || TextW(kMicro, lv) > size + 6) std::snprintf(lv, sizeof lv, "%d", m[i].level);   // too long: the number
            Text(kMicro, f.cx(), f.b() + 13, c::kText2, lv, kC);
        }
        in.top(size + 32);
    }
    if (!e || e->kind) {
        Fact(in, ic::kClock, _("Play time"), Played(e ? e->play_seconds : s.here_play_seconds));
        Fact(in, ic::kCoins, _("Money"), Group(e ? e->money : s.here_money) + " G");
        if (e && e->mix) {
            char seed[16];
            std::snprintf(seed, sizeof seed, "%04X-%04X", unsigned(e->mix_seed >> 16), unsigned(e->mix_seed & 0xffff));
            std::string what;
            for (const auto& [bit, name] : {std::pair{1, N_("containers")}, {2, N_("shops")}, {4, N_("drops")}, {8, N_("enemies")}})
                if (e->mix & bit) what += (what.empty() ? "" : xsg_lang_sep()) + std::string(_(name));
            Fact(in, ic::kSparkle, TS("Seed, %s", what.c_str()).c_str(), seed);
        }
        in.top(12);
    }
    const int lines = int(in.h / LineH(kLabel));
    if (e && e->note[0]) Para(kLabel, in.x, in.y, in.w, c::kWarn, e->note, lines);
    else if (e && !Break() && e->loadable && e->resume == PM_RESUME_ENTRANCE)
        Para(kLabel, in.x, in.y, in.w, c::kText3, _("Starts at the room entrance."), lines);
    else if (!e && !s.can_write) Para(kLabel, in.x, in.y, in.w, c::kWarn, s.why_write, lines);
    return pressed;
}

/* The save screens have no tabs above them: their own title */
void Head(const R& r) {
    const PmSave& s = Sv();
    const float mid = r.cy();
    const float w = Text(kTitle, r.x, mid, c::kText, !Title() ? _("Save") : s.total ? _("Continue") : _("Import a save"));
    std::string say;
    if (Break()) say = s.here_clear ? _("You have finished the story. Clear data keeps a record of your playthrough.") : _("The story continues after this.");
    else if (Title() && s.total) say = TNS(s.total, "%d save", "%d saves", s.total);
    Text(kRow, r.x + w + 30, mid + 8, c::kText2, say.c_str(), kL, r.w - w - 30);
    if (Entered()) AloudPage(AloudJoin({!Title() ? _("Save") : s.total ? _("Continue") : _("Import a save"), say}));
}

}  // namespace

void PartyShot(const R& r, const PmSaveMember* m, int n) {
    n = std::min(n, 3);
    for (int i = 0; i < n; ++i) Face(m[i].id, {r.x + r.w * float(i) / float(n), r.y, r.w / float(n), r.h});
}

void SaveDrop(const std::string& path) {
    const int screen = S().core.screen;
    if (screen != PM_SCREEN_CAMP && screen != PM_SCREEN_SAVE && screen != PM_SCREEN_LOAD) return;
    if (screen == PM_SCREEN_CAMP) GoPage(kPgSave);
    g_files.push_back(path);
}

void SavesFresh() {
    g_act = -1;
    g_saved = g_importing = false;
    g_list = List();
    Choose(Title() || Paused() ? Sv().newest_id : 0);
}

void PageSave(const R& body) {
    const PmSave& s = Sv();
    const bool only_load = Title() || Paused();
    const int first = only_load ? 0 : 1;    // the "New save" row
    if (Entered()) SavesFresh();
    Imports();
    R b = body;
    if (S().core.screen != PM_SCREEN_CAMP && !Paused()) Head(b.top(76, 16));   // the pause page has its own head
    if (s.problem[0]) {
        const R p = b.top(52, 14);
        Fill(p, c::kPanel, 9);
        Icon(kIcoS, ic::kWarning, p.x + 28, p.cy(), c::kWarn);
        Text(kLabel, p.x + 54, p.cy(), c::kWarn, s.problem, kL, p.w - 70);
    }
    const int rows = first + s.n;
    const float row_h = 61 + Step(kRowB, kRowB, 23) + Step(kRowB, kLabel, 28);   // as Row lays out its lines, at their size
    R left = b.left(std::floor(b.w * 0.5f), 24);
    Panel(left);
    R area = left.in(12, 10);
    if (s.total > s.n) {
        char t[64];
        TF(t, sizeof t, "Showing the newest %d of %d saves.", s.n, s.total);
        Text(kLabel, area.cx(), area.bottom(32).cy(), c::kText3, t, kC);
    }
    if (g_gen != s.gen) {                   // another list: the same save stays chosen
        g_gen = s.gen;
        int at = -1;
        for (int i = 0; i < s.n && at < 0; ++i) if (s.entries[i].id == g_id) at = first + i;
        g_list.sel = at >= 0 ? at : std::clamp(g_list.sel, 0, std::max(0, rows - 1));
        if (!g_id && first) g_list.sel = 0;
        const float y = float(g_list.sel) * row_h;
        g_list.target = std::clamp(g_list.target, y + row_h - area.h, y);
        g_act = -1;
    }

    if (!Paused() && Hit(kAlt)) { Sfx(PM_SFX_OK); AskImport(); }
    if (!rows) {
        Empty(left, ic::kFloppyDisk, _("No saves yet."));
        Panel(b);
        const R t = b.in(60, 0);
        if (Paused()) {
            Para(kBody, t.x, b.cy() - 60, t.w, c::kText2, _("The saves you make at a save point or with a quicksave (F5) show up here."));
            return;
        }
        Hint(kAlt, _("Import"));
        Para(kBody, t.x, b.cy() - 60, t.w, c::kText2,
             _("You can continue saves from a PS2. Drop a memory card image (.ps2) or a save file (.psu, .max, .psv) on this window, or select Import."));
        return;
    }

    const int hit = ListRun(g_list, area, row_h, rows, g_act < 0, [&](int i, const R& r, Look l) {
        Row(r, i < first ? nullptr : &s.entries[i - first], l);
    });
    const int sel = std::clamp(g_list.sel, 0, rows - 1);
    const PmSaveEntry* e = sel < first ? nullptr : &s.entries[sel - first];
    g_id = e ? e->id : 0;
    const std::vector<Action> act = Actions(e);
    if (g_act >= int(act.size()) || (!e && g_act >= 0) || g_list.clicked) g_act = -1;

    // OK does the likely thing: load at the title, save at a save point; in the menu it asks which
    const bool choose = e && (s.context == PM_SAVE_CTX_NONE || (act[0].id != kLoad && act[0].id != kOver));
    bool more = e && g_act < 0 && Hit(kRight);
    if (hit >= 0) {
        if (!e) Act(act[0], nullptr), g_act = -1;
        else if (choose) more = true;
        else Act(act[0], e);
        Eat();
    }
    if (more) {
        g_act = 0;
        Sfx(PM_SFX_OK);
        Eat();
    }
    if (g_act >= 0) {
        const int from = g_act, n = int(act.size());
        if (Hit(kUp)) g_act = (g_act + n - 1) % n;
        if (Hit(kDown)) g_act = (g_act + 1) % n;
        if (g_act != from) Sfx(PM_SFX_MOVE);
    }
    int pressed = -1;
    if (Detail(b, e, act, &pressed)) {
        Eat();
        Act(act[size_t(pressed)], e);
    }

    // ---- the foot
    if (g_act >= 0) {
        Hint(kOk, _(act[size_t(g_act)].label));
        Hint(kBack, _("Back"));
        if (Hit(kLeft) || Back()) g_act = -1;
    } else {
        Hint(kOk, choose ? _("Choose") : _(act[0].label));
        if (e && !choose) Hint(kRight, _("More"));
        if (Break()) {
            Hint(kBack, g_saved ? _("Continue") : _("Continue without saving"));
            if (s.here_clear && !g_saved && Back())
                AskYes(_("Continue without saving?"), _("No clear data will be created."), _("Go on"), CloseMenu, true);
        }
    }
    if (Paused()) return;      // only loading here: importing and the folder are the menu's Saves page
    Hint(kAlt, _("Import"));
    if (s.deleted_id) {
        Hint(kAlt2, _("Undo delete"));
        if (Hit(kAlt2)) {
            Send(Cmd{PM_SAVE_UNDELETE}, [](const PmReply& r) { if (r.code == PM_OK) Choose(r.val[0]), Sfx(PM_SFX_OK); });
        }
    }
#ifdef XSG_GPU_SDL
    Hint(kNextSub, _("Open folder"));
    if (Hit(kNextSub)) OpenFolder();
#endif
}

}  // namespace pcui
