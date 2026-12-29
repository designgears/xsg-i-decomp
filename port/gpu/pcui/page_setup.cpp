/* The native PC UI: the first-run setup screen.  See setup.h. */
#include "setup.h"

#include "aloud.h"
#include "app.h"
#include "file_dialog.h"
#include "../deck.h"
#include "../engine/eg_card.h"
#include "../menu/cfg.h"
#include "xsg_lang.h"
#define XSG_ISO_SAY TF   // its messages in the player's language
#include "xsg_iso_check.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace pcui {
namespace {

const char* const kIntro = N_("Select the disc image of your own copy of the game (.iso, .chd, .cso, .zso, .bin or .cue, or the SYSTEM.CNF "
                              "of a folder of its files), or drop it on this window. You only have to do this once.");

struct {
    bool up = false;
    int answer = 0;
    int code = XSG_ISO_NONE;
    int reason = XSG_ISO_NONE;    // what the game found in the image it tried (its program files: only it checks those)
    std::string path, status, detail;
    int focus = 0;             // 0 choose, 1 start, 2 quit, 3 the update check
    bool watch = false;        // the image set before is gone: looked for again each second (a drive plugged back in)
    bool unsaved = false;      // Start could not write settings.ini: said once, the next Start goes on
    std::chrono::steady_clock::time_point looked;
} g_set;

/* The path lies on a drive or a network folder that is not there now (unplugged, not mounted), rather than in a folder
   of a drive that is: a Windows drive or share that does not answer, or a missing folder right in a place where drives are
   mounted (/media/<user>, /run/media/<user>, /mnt, /Volumes). */
bool DriveGone(const std::string& path) {
    namespace fs = std::filesystem;
    std::error_code e;
    const fs::path p = fs::u8path(path);
    if (p.has_root_name() && !fs::exists(p.root_name().native() + p.root_directory().native(), e)) return true;
    fs::path child = p, up = p.parent_path();
    while (!up.empty() && up != child && !fs::exists(up, e)) child = up, up = up.parent_path();
    if (up.empty() || up == child) return false;
    const std::string u = up.generic_string(), u2 = up.parent_path().generic_string();
    return u == "/mnt" || u == "/Volumes" || u == "/media" || u == "/run/media" || u2 == "/media" || u2 == "/run/media";
}

/* An archive next to the game, big enough to hold a disc image (the game's own download is a few MB): "" if none */
std::string PackedNear(const std::string& dir) {
    namespace fs = std::filesystem;
    std::error_code e;
    for (fs::directory_iterator it(fs::u8path(dir), e), end; !e && it != end; it.increment(e)) {
        std::string ext = it->path().extension().string();
        for (char& ch : ext) ch = char(std::tolower(static_cast<unsigned char>(ch)));
        if ((ext == ".7z" || ext == ".zip" || ext == ".rar") && it->is_regular_file(e) && it->file_size(e) > (256u << 20))
            return it->path().filename().u8string();
    }
    return {};
}

void Choose() {
    AskFile(FileAsk::kOpen, {{XSG_ISO_FILTER_NAME, XSG_ISO_FILTER_EXT}, {_("All files"), "*"}}, g_set.path,
            [](const std::string& path, const std::string& error) {
                if (!path.empty()) { SetupTake(path); return; }
                if (error.empty()) return;
                std::fprintf(stderr, "[xsg-gpu] setup: file dialog failed: %s\n", error.c_str());
                g_set.code = XSG_ISO_NONE;
                g_set.status = _("The file dialog could not open");
                g_set.detail = TS("Drop the file on this window instead. (%s)", error.c_str());
            });
}

void Start() {
    const bool modified = g_set.code == XSG_ISO_MODIFIED;
    if (g_set.code != XSG_ISO_OK && !modified) return;
    if (g_set.unsaved) { g_set.answer = 1; return; }   // told the choice is not kept: the player goes on all the same
    SetupTake(g_set.path);     // again now: the file may have gone since it was picked
    if (g_set.code != XSG_ISO_OK) return;
    if (modified) xsgcfg::Set("game.modified_disc", "1");   // the player chose to play it as it is
    xsgcfg::Set("game.iso", g_set.path);
    if (!xsgcfg::SaveNow()) {   // a full disk, a folder that allows no writing: the next start would ask again, unexplained
        (void)xsgcfg::WriteFailed();   // (said here: not again on the settings screen)
        g_set.unsaved = true;
        g_set.status = _("Your choice could not be saved");
        g_set.detail = TS("Start the game plays it now, but the next start asks again: the disk may be full, or the folder may not allow "
                          "writing to %s.", xsgcfg::Path().c_str());
        return;
    }
    g_set.answer = 1;
}

}  // namespace

void SetupTake(const std::string& path, bool initial) {
    XsgIsoInfo info;
    char msg[4400];
    g_set.path = path;
    g_set.unsaved = false;
    g_set.watch = initial && !path.empty() && path.compare(0, 2, "\\\\") && path.compare(0, 2, "//");   // (not a share: a gone one keeps a look waiting)
    g_set.looked = std::chrono::steady_clock::now();
    g_set.code = xsg_iso_check(path.c_str(), &info);
    xsg_iso_message(g_set.code, &info, path.c_str(), msg, sizeof msg);
    g_set.status = msg;
    g_set.detail = path;
    if (initial && g_set.code == XSG_ISO_OK && (g_set.reason == XSG_ISO_MODIFIED || g_set.reason == XSG_ISO_OTHER_BUILD)) {
        g_set.code = g_set.reason;
        xsg_iso_message(g_set.code, &info, path.c_str(), msg, sizeof msg);
        g_set.status = msg;
    }
    if (g_set.code == XSG_ISO_MODIFIED) {
        g_set.detail = _("Its program files differ from the US release's but keep their size. Start the game to play it as it is; "
                       "this turns on Allow modified discs.");
    } else if (g_set.code == XSG_ISO_OTHER_BUILD) {
        g_set.detail = _("This port needs the program files of the North American release (SLUS-20469); a patch that changes "
                       "their size can't be used.");
    } else if (g_set.code == XSG_ISO_GONE && initial && DriveGone(path)) {
        g_set.status = _("The drive with the disc image isn't connected");
        g_set.detail = TS("Connect it and the game finds the image by itself, or choose the image again. It was at %s.", path.c_str());
    } else if (g_set.code == XSG_ISO_GONE) {
        g_set.status = initial ? _("The disc image can't be found") : _("There is no such file");
        g_set.detail = initial ? TS("It was moved or deleted. Put it back and the game finds it by itself, or choose it again. It was at %s.",
                                    path.c_str())
                               : path;
    } else if (g_set.code == XSG_ISO_PACKED) {
        g_set.detail = _("Unpack it first, with 7-Zip, The Unarchiver or the system's own tool, then choose the disc image that comes "
                         "out of it.");
    } else if (g_set.code == XSG_ISO_INCOMPLETE && info.want > info.size && info.size > 0) {
        char have[32], want[32];
        xsg_iso_size_str(info.size, have, sizeof have);
        xsg_iso_size_str(info.want, want, sizeof want);
        g_set.detail = info.want_all ? TS("It holds %s of the disc's %s: a copy or a download that stopped early leaves such a file. Copy "
                                          "it again, or make the image from the disc again.", have, want)
                                     : TS("It holds %s of at least %s: a copy or a download that stopped early leaves such a file. Copy "
                                          "it again, or make the image from the disc again.", have, want);
    } else if (g_set.code == XSG_ISO_INCOMPLETE && info.want) {
        g_set.detail = _("Its end can't be read: a copy or a download that stopped early leaves such a file. Copy it again, or make "
                         "the image from the disc again.");
    } else if (g_set.code == XSG_ISO_INCOMPLETE) {
        g_set.detail = _("The game's program file is not in it. Make the image from the disc again.");
    } else if (g_set.code == XSG_ISO_NOT_ISO) {
        g_set.detail = _("Choose the image made from your Xenosaga Episode I disc: .iso, .chd, .cso, .zso, .bin or .cue, or the SYSTEM.CNF in a folder of its files.");
    } else if (g_set.code == XSG_ISO_ONE_LAYER) {
        g_set.detail = _("XENOSAGA.20 to .24, on the second layer, are missing. Make an image of the whole disc, or copy the files of both "
                       "layers into the folder.");
    } else if (g_set.code == XSG_ISO_WRONG_GAME) {
        g_set.detail = _("This port needs Xenosaga Episode I as sold in North America (SLUS-20469).");
    }
    g_set.focus = g_set.code == XSG_ISO_OK || g_set.code == XSG_ISO_MODIFIED ? 1 : 0;
    if (!std::strcmp(xsg_lang_code(), "en")) std::fprintf(stderr, "[xsg-gpu] setup: %s -> %s\n", path.c_str(), g_set.status.c_str());
    else std::fprintf(stderr, "[xsg-gpu] setup: %s -> check result %d (xsg_iso_check.h)\n", path.c_str(), g_set.code);   // (the log is English)
}

void SetupOpen(int reason, const std::string& tried, const std::string& search_dir) {
    g_set = {};
    g_set.up = true;
    g_set.reason = reason;
    if (reason != XSG_ISO_NONE && !tried.empty()) { SetupTake(tried, true); return; }
    g_set.status = _("No disc image selected");
    if (search_dir.empty()) return;
    if (const std::string packed = PackedNear(search_dir); !packed.empty())   // (that, rather than the folder's long path)
        g_set.detail = TS("%s next to the game is still packed: unpack it first, then choose the disc image that comes out of it.",
                          packed.c_str());
    else
        g_set.detail = TS("None was found next to the game, in %s.", search_dir.c_str());
}
void SetupClose() { g_set.up = false; }
bool SetupUp() { return g_set.up; }
int SetupAnswer(std::string* path) {
    if (g_set.answer > 0) *path = g_set.path;
    return g_set.answer;
}
void SetupPress(const char* b) {
    if (!std::strcmp(b, "choose")) Choose();
    else if (!std::strcmp(b, "continue")) Start();
    else if (!std::strcmp(b, "quit")) g_set.answer = -1;
}

namespace {
// The language, before anything else is read: < > or a click goes through "auto" and the files there are (xsg_lang.h)
void Language(const R& r) {
    static std::vector<XsgLang> langs(64);
    const int n = std::min(xsg_lang_list(langs.data(), int(langs.size())), int(langs.size()));
    const std::string set = xsgcfg::CStr("display.language");
    int at = -1;   // -1: auto
    for (int i = 0; i < n; ++i)
        if (set == langs[size_t(i)].code) at = i;
    const bool focus = g_set.focus == 4, over = Over(r);
    if (over || focus) Fill(r, c::kWell, 8);
    int step = 0;
    if (focus && Hit(kLeft)) step = -1;
    if (focus && (Hit(kRight) || Hit(kOk))) step = 1;
    if (Clicked(r)) g_set.focus = 4, step = ui.nav.mouse.x < r.x + 44 ? -1 : 1;
    if (step && n) {
        at = (at + 1 + step + n + 1) % (n + 1) - 1;
        xsgcfg::Set("display.language", at < 0 ? "auto" : langs[size_t(at)].code);
        Sfx(PM_SFX_MOVE);
    }
    const ImU32 ink = focus ? c::kGold : c::kText2;
    if (focus) AloudFocus(r), AloudText({r.x, r.cy() - 4, 1, 8}, _("Language"));   // no slab: it is drawn as a well
    Icon(kIcoS, ic::kCaretLeft, r.x + 22, r.cy(), ink);
    Icon(kIcoS, ic::kCaretRight, r.r() - 22, r.cy(), ink);
    std::string name = at < 0 ? _("Same as the system") : langs[size_t(at)].name;
    if (at < 0)
        for (int i = 0; i < n; ++i)
            if (!std::strcmp(langs[size_t(i)].code, xsg_lang_code())) name += std::string(" · ") + langs[size_t(i)].name;
    Text(kRow, r.cx(), r.cy(), c::kText, name.c_str(), kC, r.w - 96);
}
}  // namespace

void PageSetup() {
    Fill({0, 0, ui.W, ui.H}, IM_COL32(9, 13, 22, 255));
    Ambient();
    if (g_set.watch && g_set.code == XSG_ISO_GONE && std::chrono::steady_clock::now() - g_set.looked > std::chrono::seconds(1)) {
        g_set.looked = std::chrono::steady_clock::now();
        if (xsg_iso_check(g_set.path.c_str(), nullptr) != XSG_ISO_GONE) SetupTake(g_set.path, true);   // back: checked as at the start
    }
    const bool ok = g_set.code == XSG_ISO_OK || g_set.code == XSG_ISO_MODIFIED, waiting = FileDialogUp();
    const float w = std::min(ui.page.w, 1200.0f);     // its text as large as the menus' rows: read from the couch too
    const R r{(ui.W - w) * 0.5f, 190, w, 660};
    Panel(r);
    R in = r.in(48, 44);
    Text(kTitle, in.x, in.y + 28, c::kText, _("Xenosaga Episode I Redux"));
    Language({in.r() - 420, in.y + 4, 420, 48});
    in.top(80);
    in.top(Para(kRow, in.x, in.y, in.w, c::kText2,
                _(kIntro)) + 30);
    // a third line when the words need it (a longer language, a long path after "It was at")
    const float detail_h = waiting ? 0 : Para(kRow, 0, 0, in.w - 110, 0, g_set.detail.c_str(), 3, false);
    const R box = in.top(std::max(150.0f, 76 + detail_h + 10), 0);
    const bool good = g_set.code == XSG_ISO_OK && !g_set.unsaved;
    const ImU32 col = waiting ? c::kText3 : good ? c::kUp : c::kWarn;
    Fill(box, c::kWell, 12);
    Fill({box.x, box.y, 4, box.h}, col);
    Icon(kIcoM, waiting ? ic::kFolderOpen : good ? ic::kCheckCircle : ic::kDisc, box.x + 48, box.y + 44, col);
    Text(kHead, box.x + 90, box.y + 44, c::kText, waiting ? _("Waiting for the file dialog") : g_set.status.c_str(), kL, box.w - 110);
    if (!waiting) Para(kRow, box.x + 90, box.y + 76, box.w - 110, c::kText2, g_set.detail.c_str(), 3);
    static std::string told;   // the screen as it opens, and the disc's state each time it changes
    if (AloudOn() && !waiting && told != g_set.status + g_set.detail) {
        AloudPage(AloudJoin({told.empty() ? _("Xenosaga Episode I Redux") : "",
                             told.empty() ? _(kIntro) : "",
                             g_set.status, g_set.detail}));
        told = g_set.status + g_set.detail;
    }
    if (const char* look = LookName(); look && xsgcfg::FirstStart()) {   // what the first start chose for the card (xsg_gpu.cpp)
        const std::string card = eg::card::Name();      // without the driver's own name for it: "(RADV NAVI31)"
        const std::string chose = TS("Graphics: %s, chosen for %s. You can change it in Settings > Graphics.", look, card.substr(0, card.find(" (")).c_str());
        Para(kRow, in.x, in.y + (box.h > 150 ? 16 : 30), in.w, c::kText3, chose.c_str(), 2);   // closer under a taller box
    }

    if (g_set.focus >= 3) (void)0;
    else if (Hit(kLeft)) g_set.focus = std::max(0, g_set.focus - (g_set.focus == 2 && !ok ? 2 : 1));
    if (g_set.focus >= 3) (void)0;
    else if (Hit(kRight)) g_set.focus = std::min(2, g_set.focus + (g_set.focus == 0 && !ok ? 2 : 1));
    if (Hit(kAlt)) Choose();
    R row{in.x, r.b() - 44 - 58, in.w, 58};
    // the update check: only for who wants it (update.h)
    const bool news = xsgcfg::GetBool("game.update_check");
    if (Hit(kUp)) g_set.focus = g_set.focus >= 3 ? 4 : 3;
    if (Hit(kDown)) g_set.focus = g_set.focus == 4 ? 3 : g_set.focus == 3 ? (ok ? 1 : 0) : g_set.focus;
    const R tick{in.x, row.y - 74, in.w, 50};
    if (Clicked(tick)) g_set.focus = 3;
    if (Over(tick) || g_set.focus == 3) Fill(tick, c::kWell, 8);
    const R box2{tick.x + 14, tick.cy() - 14, 28, 28};
    if (news) Icon(kIcoM, ic::kCheck, box2.cx(), box2.cy(), c::kGold);
    else Fill(box2, c::kText3, 0), Fill(box2.in(2, 2), IM_COL32(9, 13, 22, 255), 0);
    if (g_set.focus == 3) AloudFocus(tick);
    Text(kRow, tick.x + 60, tick.cy(), c::kText, _("Tell me at the title screen when a new version is out (asks GitHub)"), kL, tick.w - 80);
    if (g_set.focus == 3) AloudText({tick.r() - 2, tick.cy() - 4, 1, 8}, news ? _("On") : _("Off"));
    if (g_set.focus == 3 && (Hit(kOk) || Clicked(tick))) xsgcfg::Set("game.update_check", news ? "0" : "1");
    static const struct { const char* label; const char* icon; float w; } kB[] = {
        {N_("Select disc image"), ic::kFolderOpen, 320}, {N_("Start the game"), ic::kPlay, 270}, {N_("Quit"), ic::kSignOut, 160}};
    for (int i = 0; i < 3; ++i) {
        const R b = row.left(std::min(row.w, std::max(kB[i].w, TextW(kRowB, _(kB[i].label)) + 38 + 56)), 16);   // (as long as the language's label)
        const bool can = i == 0 ? !waiting : i == 1 ? ok : true;
        if (can && Clicked(b)) g_set.focus = i;
        if (!Button(b, _(kB[i].label), g_set.focus == i, can, kB[i].icon) || !can) continue;
        if (i == 0) Choose();
        else if (i == 1) Start();
        else g_set.answer = -1;
        break;
    }
    Hint(kOk, _("Choose"));
    Hint(kAlt, _("Select disc image"));
}

}  // namespace pcui
