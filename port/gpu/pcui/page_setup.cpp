/* The native PC UI: the first-run setup screen.  See setup.h. */
#include "setup.h"

#include "app.h"
#include "file_dialog.h"
#include "../deck.h"
#include "../engine/eg_card.h"
#include "../menu/cfg.h"
#include "xsg_iso_check.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace pcui {
namespace {

struct {
    bool up = false;
    int answer = 0;
    int code = XSG_ISO_NONE;
    int reason = XSG_ISO_NONE;    // what the game found in the image it tried (its program files: only it checks those)
    std::string path, status, detail;
    int focus = 0;             // 0 choose, 1 start, 2 quit, 3 the update check
} g_set;

void Choose() {
    AskFile(FileAsk::kOpen, {{XSG_ISO_FILTER_NAME, XSG_ISO_FILTER_EXT}, {"All files", "*"}}, g_set.path,
            [](const std::string& path, const std::string& error) {
                if (!path.empty()) { SetupTake(path); return; }
                if (error.empty()) return;
                std::fprintf(stderr, "[xsg-gpu] setup: file dialog failed: %s\n", error.c_str());
                g_set.code = XSG_ISO_NONE;
                g_set.status = "The file dialog could not open";
                g_set.detail = "Drop the file on this window instead. (" + error + ")";
            });
}

void Start() {
    const bool modified = g_set.code == XSG_ISO_MODIFIED;
    if (g_set.code != XSG_ISO_OK && !modified) return;
    SetupTake(g_set.path);     // again now: the file may have gone since it was picked
    if (g_set.code != XSG_ISO_OK) return;
    if (modified) xsgcfg::Set("game.modified_disc", "1");   // the player chose to play it as it is
    xsgcfg::Set("game.iso", g_set.path);
    xsgcfg::SaveNow();
    g_set.answer = 1;
}

}  // namespace

void SetupTake(const std::string& path, bool initial) {
    XsgIsoInfo info;
    char msg[4400];
    g_set.path = path;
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
        g_set.detail = "Its program files differ from the US release's but keep their size. Start the game to play it as it is; "
                       "this turns on Allow modified discs.";
    } else if (g_set.code == XSG_ISO_OTHER_BUILD) {
        g_set.detail = "This port needs the program files of the North American release (SLUS-20469); a patch that changes "
                       "their size can't be used.";
    } else if (g_set.code == XSG_ISO_GONE) {
        g_set.status = initial ? "The disc image can't be found" : "There is no such file";
        g_set.detail = path + (initial ? " was moved or deleted. Choose it again." : "");
    } else if (g_set.code == XSG_ISO_NOT_ISO) {
        g_set.detail = "Choose the image made from your Xenosaga Episode I disc: .iso, .chd, .cso, .zso, .bin or .cue, or the SYSTEM.CNF in a folder of its files.";
    } else if (g_set.code == XSG_ISO_ONE_LAYER) {
        g_set.detail = "XENOSAGA.20 to .24, on the second layer, are missing. Make an image of the whole disc, or copy the files of both "
                       "layers into the folder.";
    } else if (g_set.code == XSG_ISO_WRONG_GAME) {
        g_set.detail = "This port needs Xenosaga Episode I as sold in North America (SLUS-20469).";
    }
    g_set.focus = g_set.code == XSG_ISO_OK || g_set.code == XSG_ISO_MODIFIED ? 1 : 0;
    std::fprintf(stderr, "[xsg-gpu] setup: %s -> %s\n", path.c_str(), g_set.status.c_str());
}

void SetupOpen(int reason, const std::string& tried, const std::string& search_dir) {
    g_set = {};
    g_set.up = true;
    g_set.reason = reason;
    if (reason != XSG_ISO_NONE && !tried.empty()) { SetupTake(tried, true); return; }
    g_set.status = "No disc image selected";
    if (!search_dir.empty()) g_set.detail = "None was found next to the game, in " + search_dir + ".";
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

void PageSetup() {
    Fill({0, 0, ui.W, ui.H}, IM_COL32(9, 13, 22, 255));
    Ambient();
    const bool ok = g_set.code == XSG_ISO_OK || g_set.code == XSG_ISO_MODIFIED, waiting = FileDialogUp();
    const float w = std::min(ui.page.w, 1200.0f);     // its text as large as the menus' rows: read from the couch too
    const R r{(ui.W - w) * 0.5f, 190, w, 660};
    Panel(r);
    R in = r.in(48, 44);
    Text(kTitle, in.x, in.y + 28, c::kText, "Xenosaga Episode I");
    in.top(80);
    in.top(Para(kRow, in.x, in.y, in.w, c::kText2,
                "Select the disc image of your own copy of the game (.iso, .chd, .cso, .zso, .bin or .cue, or the SYSTEM.CNF "
                "of a folder of its files), or drop it on this window. "
                "You only have to do this once.") + 30);
    const R box = in.top(150, 0);
    const ImU32 col = waiting ? c::kText3 : g_set.code == XSG_ISO_OK ? c::kUp : c::kWarn;
    Fill(box, c::kWell, 12);
    Fill({box.x, box.y, 4, box.h}, col);
    Icon(kIcoM, waiting ? ic::kFolderOpen : g_set.code == XSG_ISO_OK ? ic::kCheckCircle : ic::kDisc, box.x + 48, box.y + 44, col);
    Text(kHead, box.x + 90, box.y + 44, c::kText, waiting ? "Waiting for the file dialog" : g_set.status.c_str(), kL, box.w - 110);
    if (!waiting) Para(kRow, box.x + 90, box.y + 76, box.w - 110, c::kText2, g_set.detail.c_str(), 2);
    if (const char* look = LookName(); look && xsgcfg::FirstStart()) {   // what the first start chose for the card (xsg_gpu.cpp)
        const std::string card = eg::card::Name();      // without the driver's own name for it: "(RADV NAVI31)"
        const std::string chose = std::string("Graphics: ") + look + ", chosen for " + card.substr(0, card.find(" (")) + ". You can change it in Settings > Graphics.";
        Para(kRow, in.x, in.y + 30, in.w, c::kText3, chose.c_str(), 2);
    }

    if (g_set.focus == 3) (void)0;
    else if (Hit(kLeft)) g_set.focus = std::max(0, g_set.focus - (g_set.focus == 2 && !ok ? 2 : 1));
    if (g_set.focus == 3) (void)0;
    else if (Hit(kRight)) g_set.focus = std::min(2, g_set.focus + (g_set.focus == 0 && !ok ? 2 : 1));
    if (Hit(kAlt)) Choose();
    R row{in.x, r.b() - 44 - 58, in.w, 58};
    // the update check: only for who wants it (update.h)
    const bool news = xsgcfg::GetBool("game.update_check");
    if (Hit(kUp)) g_set.focus = 3;
    if (Hit(kDown) && g_set.focus == 3) g_set.focus = ok ? 1 : 0;
    const R tick{in.x, row.y - 74, in.w, 50};
    if (Clicked(tick)) g_set.focus = 3;
    if (Over(tick) || g_set.focus == 3) Fill(tick, c::kWell, 8);
    const R box2{tick.x + 14, tick.cy() - 14, 28, 28};
    if (news) Icon(kIcoM, ic::kCheck, box2.cx(), box2.cy(), c::kGold);
    else Fill(box2, c::kText3, 0), Fill(box2.in(2, 2), IM_COL32(9, 13, 22, 255), 0);
    Text(kRow, tick.x + 60, tick.cy(), c::kText, "Tell me at the title screen when a new version is out (asks GitHub)", kL, tick.w - 80);
    if (g_set.focus == 3 && (Hit(kOk) || Clicked(tick))) xsgcfg::Set("game.update_check", news ? "0" : "1");
    static const struct { const char* label; const char* icon; float w; } kB[] = {
        {"Select disc image", ic::kFolderOpen, 320}, {"Start the game", ic::kPlay, 270}, {"Quit", ic::kSignOut, 160}};
    for (int i = 0; i < 3; ++i) {
        const R b = row.left(kB[i].w, 16);
        const bool can = i == 0 ? !waiting : i == 1 ? ok : true;
        if (can && Clicked(b)) g_set.focus = i;
        if (!Button(b, kB[i].label, g_set.focus == i, can, kB[i].icon) || !can) continue;
        if (i == 0) Choose();
        else if (i == 1) Start();
        else g_set.answer = -1;
        break;
    }
    Hint(kOk, "Choose");
    Hint(kAlt, "Select disc image");
}

}  // namespace pcui
