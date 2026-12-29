/* The update check.  See update.h.
 * One GET of the public address below, with no cookie, no account and nothing about the player or the PC in it. */
#include "update.h"

#include "ach.h"
#include "../menu/cfg.h"
#include "../menu/menu.h"

#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

namespace pcui {
namespace {

constexpr const char* kLatest = "https://api.github.com/repos/designgears/xenosaga-redux/releases/latest";
constexpr const char* kPage = "https://github.com/designgears/xenosaga-redux/releases/latest";

enum { kNever, kAsking, kFailed, kNone, kKnown };
std::atomic<int> g_state{kNever};
std::mutex g_mu;
std::string g_tag;                             // under g_mu

/* "v0.1.48", "v0.1.48-5-g08132c3c (2026-12-25)": the three numbers; false without them.  Each of at most six digits: the answer
   comes from the internet, and sscanf's %d may not be given more than an int holds. */
bool Numbers(const std::string& v, std::array<int, 3>* n) {
    size_t i = 1;
    if (v.empty() || v[0] != 'v') return false;
    for (int k = 0; k < 3; ++k) {
        if (k && (i >= v.size() || v[i++] != '.')) return false;
        int x = 0, digits = 0;
        for (; i < v.size() && v[i] >= '0' && v[i] <= '9' && digits <= 6; ++i, ++digits) x = x * 10 + (v[i] - '0');
        if (!digits || digits > 6) return false;
        (*n)[k] = x;
    }
    return true;
}

/* The answer's "tag_name": shown on the screen, so only what a version's name can be made of */
std::string Tag(const std::string& json) {
    static const char kKey[] = "\"tag_name\"";
    size_t i = json.find(kKey);
    if (i == std::string::npos) return "";
    i = json.find_first_not_of(" \t\r\n:", i + sizeof kKey - 1);
    if (i == std::string::npos || json[i] != '"') return "";
    const size_t end = json.find('"', ++i);
    if (end == std::string::npos || end - i > 24) return "";
    const std::string t = json.substr(i, end - i);
    for (const char ch : t)
        if (!std::isalnum(static_cast<unsigned char>(ch)) && !std::strchr(".-_", ch)) return "";
    std::array<int, 3> n;
    return Numbers(t, &n) ? t : "";
}

/* A test's own server, on this PC only, and the version it pretends to run */
const char* TestUrl() {
    const char* t = std::getenv("XSG_UPDATE_TEST_URL");
    return t && !std::strncmp(t, "http://127.0.0.1:", 17) ? t : nullptr;
}
bool Mine(std::array<int, 3>* n) {             // false: a build from a copy of the source without the releases' tags
    const char* t = TestUrl() ? std::getenv("XSG_UPDATE_TEST_VERSION") : nullptr;
    return Numbers(t ? t : xsgmenu::Version(), n);
}

}  // namespace

void UpdateAsk() {
    int was = g_state;
    if (was == kAsking || !g_state.compare_exchange_strong(was, kAsking)) return;
    std::thread([url = std::string(TestUrl() ? TestUrl() : kLatest)] {
        std::string body;
        const int status = WebGet(url, "xsg-update-check", 1u << 20, &body);
        const std::string tag = status == 200 ? Tag(body) : "";
        std::fprintf(stderr, "[xsg-gpu] update check: answer %d, newest release %s\n", status, tag.empty() ? "unknown" : tag.c_str());
        {
            std::lock_guard<std::mutex> l(g_mu);
            if (!tag.empty()) g_tag = tag;
        }
        g_state = !tag.empty() ? kKnown : status == 404 ? kNone : kFailed;
    }).detach();
}

void UpdatePoll() {
    static bool asked;
    if (asked || !xsgcfg::GetBool("game.update_check")) return;
    asked = true;
    UpdateAsk();
}

std::string UpdateNew() {
    if (g_state == kNever) return "";
    std::lock_guard<std::mutex> l(g_mu);
    std::array<int, 3> mine, newest;
    return Mine(&mine) && Numbers(g_tag, &newest) && newest > mine ? g_tag : "";
}

std::string UpdateLine() {
    switch (g_state) {
    case kNever: return _("Not checked");
    case kAsking: return _("Checking\xe2\x80\xa6");
    case kFailed: return _("No answer");
    case kNone: return _("None released yet");
    default: break;
    }
    const std::string n = UpdateNew();
    std::lock_guard<std::mutex> l(g_mu);
    std::array<int, 3> mine;
    return !n.empty() ? TS("%s is available", n.c_str()) : Mine(&mine) ? TS("%s, you are up to date", g_tag.c_str()) : g_tag;
}

void UpdateOpen() {
#ifdef XSG_GPU_SDL
    if (!SDL_OpenURL(kPage)) {
        std::fprintf(stderr, "[xsg-gpu] update check: cannot open %s: %s\n", kPage, SDL_GetError());
        Toast(_("The browser could not be opened."), true);
    }
#endif
}

}  // namespace pcui
