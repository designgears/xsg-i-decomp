/* RetroAchievements: the network, for the game's client (port/docs/ACHIEVEMENTS.md).  The game process asks for a
 * request in a slot of the shared block; a thread here sends it (libcurl on Linux, WinHTTP on Windows) and puts the
 * answer back.  Only the server is ever asked: retroachievements.org and its pictures, or the one host that
 * achievements.host names; anything else is refused before a connection is made.  Redirects are not followed.
 * (The update check, update.cpp, sends its one request through WebGet.)
 * The badges are fetched the same way and kept in the cache folder. */
#include "ach.h"

#include "../menu/menu.h"
#include "../menu/menu_render.h"

#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#include <winhttp.h>
#else
#include <curl/curl.h>
#ifdef __linux__
#include <dlfcn.h>
#endif
#endif

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG   /* the badges are PNGs; stb_image 2.26 reads damaged JPEGs past its tables */
#define STBI_NO_STDIO
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_image.h"
#pragma GCC diagnostic pop

namespace pcui {
namespace {

AchShared* g_sh;

/* The User-Agent, the same on every request: "XenosagaRedux/0.1.53 (Linux) rcheevos/12.5".  The site knows a client by its
 * name and wants a version of numbers only, so of `git describe` the tag's numbers count (0.0.0 without a tag). */
const char* Agent() {
#if defined(_WIN32)
    const char* const os = "Windows";
#elif defined(__APPLE__)
    const char* const os = "macOS";
#else
    const char* const os = "Linux";
#endif
    static const std::string agent = [&] {
        const std::string v = xsgmenu::Version();
        int a = 0, b = 0, c = 0;
        if (std::sscanf(v.c_str(), "v%d.%d.%d", &a, &b, &c) != 3) a = b = c = 0;
        const std::string s = "XenosagaRedux/" + std::to_string(a) + "." + std::to_string(b) + "." + std::to_string(c) + " (" + os + ") " +
                              std::string(g_sh->clause, strnlen(g_sh->clause, sizeof g_sh->clause));
        std::fprintf(stderr, "[ach] User-Agent \"%s\"\n", s.c_str());
        return s;
    }();
    return agent.c_str();
}

/* ------------------------------------------------------------- which hosts */
struct Where { std::string scheme, host, port; };
bool Split(const std::string& url, Where* w) {
    const size_t s = url.find("://");
    if (s == std::string::npos) return false;
    w->scheme = url.substr(0, s);
    const size_t h = s + 3, end = url.find_first_of("/?#", h);
    std::string hp = url.substr(h, end == std::string::npos ? std::string::npos : end - h);
    if (hp.empty() || hp.find('@') != std::string::npos) return false;   // no names and passwords in the address
    const size_t c = hp.rfind(':');
    w->port = c == std::string::npos ? (w->scheme == "https" ? "443" : "80") : hp.substr(c + 1);
    w->host = c == std::string::npos ? hp : hp.substr(0, c);
    for (char& ch : w->host) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return w->scheme == "https" || w->scheme == "http";
}

/* The server rcheevos talks to by default, its pictures, or only the stand-in named in the settings */
bool Allowed(const std::string& url) {
    Where w, o;
    if (!Split(url, &w)) return false;
    const char* host = g_sh->host;
    if (host[0]) return Split(host, &o) && o.scheme == w.scheme && o.host == w.host && o.port == w.port;
    return w.scheme == "https" && w.port == "443" && (w.host == "retroachievements.org" || w.host == "media.retroachievements.org");
}

/* ------------------------------------------------------------- one request */
struct Reply {
    int status = 0;            // 0: none came
    std::vector<char> body;
    size_t cap = 0;
    bool over = false;         // larger than cap: dropped
};

#ifdef _WIN32
std::wstring Wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? size_t(n) : 1, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    w.resize(w.size() - 1);
    return w;
}

void Http(const std::string& url, const char* agent, const char* post, size_t post_n, const char* type, Reply* out) {
    wchar_t host[256], path[2048], extra[2048];
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof uc;
    uc.lpszHostName = host, uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path, uc.dwUrlPathLength = 2048;
    uc.lpszExtraInfo = extra, uc.dwExtraInfoLength = 2048;
    const std::wstring wurl = Wide(url);
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) return;
    const std::wstring target = std::wstring(path, uc.dwUrlPathLength) + std::wstring(extra, uc.dwExtraInfoLength);
    HINTERNET s = WinHttpOpen(Wide(agent).c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET c = s ? WinHttpConnect(s, std::wstring(host, uc.dwHostNameLength).c_str(), uc.nPort, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, post ? L"POST" : L"GET", target.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                         uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                    : nullptr;
    if (r) {
        WinHttpSetTimeouts(r, 10000, 10000, 30000, 30000);
        DWORD off = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off);
        const std::wstring hdr = post && type && *type ? L"Content-Type: " + Wide(type) : L"";
        if (WinHttpSendRequest(r, hdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdr.c_str(), hdr.empty() ? 0 : DWORD(-1),
                               const_cast<char*>(post), DWORD(post_n), DWORD(post_n), 0) &&
            WinHttpReceiveResponse(r, nullptr)) {
            DWORD code = 0, sz = sizeof code;
            WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz,
                                WINHTTP_NO_HEADER_INDEX);
            DWORD avail = 0;
            bool ok = true;
            while (ok && WinHttpQueryDataAvailable(r, &avail) && avail) {
                if (out->body.size() + avail > out->cap) { out->over = true; break; }
                const size_t at = out->body.size();
                out->body.resize(at + avail);
                DWORD got = 0;
                ok = WinHttpReadData(r, out->body.data() + at, avail, &got);
                out->body.resize(at + got);
            }
            if (ok) out->status = int(code);
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
}
#else
/* libcurl's functions.  On Linux the system's libcurl.so.4 is opened when the network starts, not linked: xsg-gpu (and the
   AppImage) then start on a system without it, only with no achievements; and it is the system's own libcurl, which finds
   the system's certificates (a copy in the AppImage would look for them where the PC that built it keeps them).
   macOS always has libcurl: linked there. */
struct Curl {
    decltype(&curl_global_init) global_init = nullptr;
    decltype(&curl_easy_init) easy_init = nullptr;
    decltype(&curl_easy_setopt) easy_setopt = nullptr;
    decltype(&curl_easy_perform) easy_perform = nullptr;
    decltype(&curl_easy_getinfo) easy_getinfo = nullptr;
    decltype(&curl_easy_cleanup) easy_cleanup = nullptr;
    decltype(&curl_slist_append) slist_append = nullptr;
    decltype(&curl_slist_free_all) slist_free_all = nullptr;
} g_curl;

bool CurlOpen() {
#ifdef __linux__
    void* so = dlopen("libcurl.so.4", RTLD_NOW | RTLD_LOCAL);
    if (!so) {
        std::fprintf(stderr, "[ach] no libcurl.so.4 on this system (%s): achievements and the update check cannot reach their servers\n", dlerror());
        return false;
    }
    Curl c;
#define XSG_CURL(f) (c.f = reinterpret_cast<decltype(c.f)>(dlsym(so, "curl_" #f)))
    if (!(XSG_CURL(global_init) && XSG_CURL(easy_init) && XSG_CURL(easy_setopt) && XSG_CURL(easy_perform) && XSG_CURL(easy_getinfo) &&
          XSG_CURL(easy_cleanup) && XSG_CURL(slist_append) && XSG_CURL(slist_free_all))) {
        std::fprintf(stderr, "[ach] libcurl.so.4 lacks curl_* functions: achievements cannot reach the server\n");
        return false;
    }
#undef XSG_CURL
    g_curl = c;
#else
    g_curl = {&curl_global_init, &curl_easy_init, &curl_easy_setopt, &curl_easy_perform, &curl_easy_getinfo, &curl_easy_cleanup,
              &curl_slist_append, &curl_slist_free_all};
#endif
    return g_curl.global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

size_t Sink(char* p, size_t size, size_t n, void* u) {
    Reply* out = static_cast<Reply*>(u);
    const size_t k = size * n;
    if (out->body.size() + k > out->cap) { out->over = true; return 0; }
    out->body.insert(out->body.end(), p, p + k);
    return k;
}

void Http(const std::string& url, const char* agent, const char* post, size_t post_n, const char* type, Reply* out) {
    CURL* h = g_curl.easy_init ? g_curl.easy_init() : nullptr;   // (none: libcurl did not open)
    if (!h) return;
    curl_slist* hdr = nullptr;
    g_curl.easy_setopt(h, CURLOPT_URL, url.c_str());
    g_curl.easy_setopt(h, CURLOPT_USERAGENT, agent);
    g_curl.easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    g_curl.easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 10L);
    g_curl.easy_setopt(h, CURLOPT_TIMEOUT, 30L);
    g_curl.easy_setopt(h, CURLOPT_FOLLOWLOCATION, 0L);
#if LIBCURL_VERSION_NUM >= 0x075500
    g_curl.easy_setopt(h, CURLOPT_PROTOCOLS_STR, "http,https");
#endif
    g_curl.easy_setopt(h, CURLOPT_WRITEFUNCTION, Sink);
    g_curl.easy_setopt(h, CURLOPT_WRITEDATA, out);
    if (post) {
        g_curl.easy_setopt(h, CURLOPT_POSTFIELDSIZE, long(post_n));
        g_curl.easy_setopt(h, CURLOPT_POSTFIELDS, post);
        if (type && *type) hdr = g_curl.slist_append(hdr, (std::string("Content-Type: ") + type).c_str());
        g_curl.easy_setopt(h, CURLOPT_HTTPHEADER, hdr);
    }
    if (g_curl.easy_perform(h) == CURLE_OK) {
        long code = 0;
        g_curl.easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
        out->status = int(code);
    }
    g_curl.slist_free_all(hdr);
    g_curl.easy_cleanup(h);
}
#endif

/* Before the first request, whoever makes it */
void NetOpen() {
    static std::once_flag once;
    std::call_once(once, [] {
#ifndef _WIN32
        CurlOpen();
#endif
    });
}

void Wipe(void* p, size_t n) {
    volatile unsigned char* b = static_cast<volatile unsigned char*>(p);
    while (n--) *b++ = 0;
}

#ifdef _WIN32
/* The 64-bit game's token (achievements.c, token_write): that game runs code built for Linux, without DPAPI, so it is
   encrypted ("xsg:protect", the text) or opened ("xsg:unprotect", the file's blob in hex) here, for the Windows user,
   the same blob as the 32-bit game makes itself; false: not such a request */
bool Dpapi(const std::string& url, const std::vector<char>& post, Reply* out) {
    const bool seal = url == "xsg:protect";
    if (!seal && url != "xsg:unprotect") return false;
    std::vector<BYTE> in;
    if (seal) in.assign(post.begin(), post.end());
    for (size_t k = 0; !seal && k + 1 < post.size(); k += 2) {
        auto nib = [](char c) { return c >= 'a' ? c - 'a' + 10 : c - '0'; };
        in.push_back(BYTE(nib(post[k]) << 4 | nib(post[k + 1])));
    }
    DATA_BLOB a{DWORD(in.size()), in.data()}, b{0, nullptr};
    const BOOL ok = seal ? CryptProtectData(&a, L"Xenosaga PC RetroAchievements", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &b)
                         : CryptUnprotectData(&a, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &b);
    if (!in.empty()) Wipe(in.data(), in.size());
    out->status = ok ? 200 : 400;
    if (ok) {
        out->body.assign(b.pbData, b.pbData + b.cbData);
        Wipe(b.pbData, b.cbData);
        LocalFree(b.pbData);
    }
    return true;
}
#else
bool Dpapi(const std::string&, const std::vector<char>&, Reply*) { return false; }   // (only the Windows game asks)
#endif

/* A slot the game has filled: sent, answered, and what was posted (a password, a token) wiped here */
void Serve(int i) {
    AchSlot& s = g_sh->slot[i];
    const std::string url(s.url, strnlen(s.url, ACH_URL));
    const uint32_t pn = s.post_len < ACH_POST ? s.post_len : 0;
    std::vector<char> post(s.post, s.post + pn);
    const std::string type(s.type, strnlen(s.type, sizeof s.type));
    Reply r;
    r.cap = ACH_BODY;
    const bool here = Dpapi(url, post, &r);
    if (!here && Allowed(url)) Http(url, Agent(), pn ? post.data() : nullptr, pn, type.c_str(), &r);
    else if (!here) std::fprintf(stderr, "[ach] refused: %.*s is not the achievements server\n", int(url.find('?') == std::string::npos ? url.size() : url.find('?')), url.c_str());
    if (!post.empty()) Wipe(post.data(), post.size());
    s.status = r.over ? 0 : r.status;
    s.len = r.over ? ACH_BODY + 1 : uint32_t(r.body.size());
    if (!r.over && !r.body.empty()) std::memcpy(s.body, r.body.data(), r.body.size());
    if (!r.body.empty()) Wipe(r.body.data(), r.body.size());   // (a login's answer has the token; so has an opened one)
    __atomic_store_n(&s.state, uint32_t(ACH_SLOT_DONE), __ATOMIC_RELEASE);
}

/* ------------------------------------------------------------- badges */
struct Badge {
    int state = 0;             // 0 asked, 1 fetched (px), 2 a texture, 3 none
    Picture pic;
    std::vector<uint32_t> px;
    int w = 0, h = 0;
};
std::mutex g_mu;                                  // g_badge, g_wanted
std::condition_variable g_wake;                   // a badge is wanted
std::unordered_map<std::string, Badge> g_badge;
std::deque<std::string> g_wanted;
std::atomic<int> g_fetched{0};

std::string CacheFile(const std::string& url) {
    uint64_t f = 1469598103934665603ull;          // FNV-1a: one file per address, the host included
    for (unsigned char ch : url) f = (f ^ ch) * 1099511628211ull;
    const std::string dir = CacheDir();
    if (dir.empty()) return "";
    const std::string sub = dir + "/achievements";
    mkdir(sub.c_str(), 0755);
    char name[40];
    std::snprintf(name, sizeof name, "/%016llx.img", static_cast<unsigned long long>(f));
    return sub + name;
}

void FetchBadge(const std::string& url) {
    const std::string file = CacheFile(url);
    std::vector<unsigned char> data;
    if (FILE* f = file.empty() ? nullptr : std::fopen(file.c_str(), "rb")) {
        unsigned char buf[16384];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) data.insert(data.end(), buf, buf + n);
        std::fclose(f);
    }
    if (data.empty() && Allowed(url)) {
        Reply r;
        r.cap = 2u << 20;
        Http(url, Agent(), nullptr, 0, nullptr, &r);
        if (r.status == 200 && !r.over) {
            data.assign(r.body.begin(), r.body.end());
            if (FILE* f = file.empty() ? nullptr : std::fopen(file.c_str(), "wb")) {
                std::fwrite(data.data(), 1, data.size(), f);
                std::fclose(f);
            }
        }
    }
    int w = 0, h = 0, comp = 0;
    unsigned char* px = data.empty() ? nullptr : stbi_load_from_memory(data.data(), int(data.size()), &w, &h, &comp, 4);
    std::lock_guard<std::mutex> l(g_mu);
    Badge& b = g_badge[url];
    if (px && w > 0 && h > 0 && w <= 512 && h <= 512) {
        b.px.assign(reinterpret_cast<const uint32_t*>(px), reinterpret_cast<const uint32_t*>(px) + size_t(w) * size_t(h));
        b.w = w, b.h = h, b.state = 1;
        g_fetched = 1;
    } else {
        b.state = 3;
        if (!file.empty()) std::remove(file.c_str());   /* a copy cut short or damaged: fetched again next time */
    }
    stbi_image_free(px);
}

/* ------------------------------------------------------------- the worker */
std::atomic<bool> g_working{false};
std::once_flag g_started;

/* Runs only while achievements are on: with them off, nothing here wakes up, let alone connects */
void Work() {
    NetOpen();
    std::call_once(g_started, [] {
        std::thread([] {       // the badges, one after the other; it only waits until one is wanted
            for (;;) {
                std::string url;
                {
                    std::unique_lock<std::mutex> l(g_mu);
                    g_wake.wait(l, [] { return !g_wanted.empty(); });
                    url = std::move(g_wanted.front());
                    g_wanted.pop_front();
                }
                FetchBadge(url);
            }
        }).detach();
    });
    for (;;) {
        for (int i = 0; i < ACH_SLOTS; ++i) {
            uint32_t asked = ACH_SLOT_ASKED;
            if (__atomic_compare_exchange_n(&g_sh->slot[i].state, &asked, uint32_t(ACH_SLOT_BUSY), false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
                std::thread(Serve, i).detach();   // one slow answer does not hold up the others
        }
        if (__atomic_load_n(&g_sh->state.status, __ATOMIC_RELAXED) == ACH_ST_OFF) {
            g_working = false;   // AchNetPoll starts it again when they are switched on
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
}

}  // namespace

void AchNetInit(void* shm_base) {
    if (!shm_base || g_sh) return;
    if (static_cast<const GpuShm*>(shm_base)->version < XSG_GPU_VERSION) return;   // a recording made before the block
    g_sh = reinterpret_cast<AchShared*>(static_cast<uint8_t*>(shm_base) + XSG_GPU_ACH_OFF);
}

void AchNetPoll() {
    if (g_sh && !g_working.load(std::memory_order_relaxed) && __atomic_load_n(&g_sh->state.status, __ATOMIC_RELAXED) != ACH_ST_OFF &&
        !g_working.exchange(true))
        std::thread(Work).detach();
}

AchShared* AchShm() { return g_sh; }

int WebGet(const std::string& url, const char* agent, size_t most, std::string* body) {
    NetOpen();
    Reply r;
    r.cap = most;
    Http(url, agent, nullptr, 0, nullptr, &r);
    if (r.over) return 0;
    body->assign(r.body.begin(), r.body.end());
    return r.status;
}

Picture AchBadge(const char* url) {
    if (!g_sh || !url || !*url) return {};
    std::lock_guard<std::mutex> l(g_mu);
    auto it = g_badge.find(url);
    if (it == g_badge.end()) {
        g_badge[url];
        g_wanted.emplace_back(url);
        g_wake.notify_one();
        return {};
    }
    return it->second.pic;
}

void AchBadgesPump() {
    if (!g_fetched.exchange(0)) return;
    std::lock_guard<std::mutex> l(g_mu);
    for (auto& [url, b] : g_badge)
        if (b.state == 1) {
            b.pic = {xsgmenu::RenderTexture(0, b.px.data(), uint32_t(b.w), uint32_t(b.h)), float(b.w), float(b.h)};
            std::vector<uint32_t>().swap(b.px);
            b.state = 2;
        }
}

}  // namespace pcui
