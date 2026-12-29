/*
 * Settings table and ~/.config/xsg/settings.ini (port/docs/MENU.md).
 * Structure after TotK Recomp's runtime/cfg.h (MIT, Copyright (c) 2026
 * Valiantsin Dzerakh): a meta table {key, default, values, live}, ini >
 * default, a debounced save.  Our own implementation.  The table itself is
 * port/runtime/xsg_settings_table.h, shared with the game process.
 */
#include "cfg.h"
#include "xsg_settings_check.h"

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif
#include <vector>


namespace xsgcfg {
namespace {

const Meta kTable[] = {
#define XSG_SETTING(key, env, def, values, live, desc) {key, env, def, values, live != 0, desc},
#include "xsg_settings_table.h"
#undef XSG_SETTING
};
constexpr int kN = int(sizeof kTable / sizeof kTable[0]);

// section (lower case) -> key (as written) -> value
std::map<std::string, std::map<std::string, std::string>> g_ini;
std::vector<std::string> g_order;   // section order for writing
unsigned g_version = 1;
bool g_dirty, g_first;
std::chrono::steady_clock::time_point g_dirty_at, g_retry_at;   // g_retry_at: after a write that failed (a full disk, a held file)
bool g_failing, g_tell;   // the last write failed; the player is yet to hear of it (WriteFailed)
std::string g_path;
std::map<std::string, std::string> g_cstr;   // CStr() storage
std::map<std::string, std::string> g_held;   // Hold(): over the ini, never written
std::map<std::string, std::string> g_lowered;   // Lower(): over the ini until Set() on the key, never written
std::recursive_mutex g_lock;                 // [display] frame_rate's thread reads settings too

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void Log(const char* fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    std::fprintf(stderr, "[xsg-gpu] cfg: %s\n", b);
}

std::string Lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string Trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
void Split(const char* key, std::string* sec, std::string* name) {
    const char* d = std::strchr(key, '.');
    *sec = d ? std::string(key, d - key) : std::string();
    *name = d ? d + 1 : key;
}
std::map<std::string, std::string>& Sec(const std::string& s) {
    std::string l = Lower(s);
    if (!g_ini.count(l)) g_order.push_back(l);
    return g_ini[l];
}
/* Case-insensitive lookup in a section. */
const std::string* Lookup(const std::string& sec, const std::string& name) {
    auto it = g_ini.find(Lower(sec));
    if (it == g_ini.end()) return nullptr;
    for (auto& [k, v] : it->second)
        if (Lower(k) == Lower(name)) return &v;
    return nullptr;
}

int ReadFile(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return -1;
    char part[1024];
    std::string sec, line;
    int n = 0;
    while (std::fgets(part, sizeof part, f)) {
        line += part;   // a line longer than the buffer comes in parts: its tail is not a line of its own, and is written back whole
        if ((line.empty() || line.back() != '\n') && !std::feof(f)) continue;   // (a NUL byte ends a part early)
        std::string l = Trim(line);
        line.clear();
        if (l.empty() || l[0] == '#' || l[0] == ';') continue;
        if (l[0] == '[') { sec = Lower(Trim(l.substr(1, l.find(']') - 1))); Sec(sec); continue; }
        size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        std::string k = Trim(l.substr(0, eq)), v = Trim(l.substr(eq + 1));
        const Meta* m = Find((sec + "." + Lower(k)).c_str());
        if (size_t h = v.find(" #"); h != std::string::npos && (!m || m->values)) v = Trim(v.substr(0, h));   // trailing comment; free text (a path) may hold " #"
        auto& s = Sec(sec);
        for (auto it = s.begin(); it != s.end();)   // one entry per key, any case
            it = Lower(it->first) == Lower(k) ? s.erase(it) : std::next(it);
        s[k] = v;
        n++;
    }
    std::fclose(f);
    return n;
}

std::string ConfigDir() {
#ifdef _WIN32
    if (std::string a = XsgWinDir("APPDATA"); !a.empty()) return a + "/xsg";   // %APPDATA%\xsg
#endif
    if (const char* x = std::getenv("XDG_CONFIG_HOME"); x && *x) return std::string(x) + "/xsg";
    if (const char* h = std::getenv("HOME"); h && *h) return std::string(h) + "/.config/xsg";
    return ".";
}

// An older version's file is about to be rewritten (a section renamed, a setting replaced): it is kept as it was, as
// settings.ini.old, so that going back to that version loses nothing.
void KeepOld() {
    static bool kept;
    if (kept) return;
    kept = true;
    FILE* f = std::fopen(g_path.c_str(), "rb");
    FILE* o = f ? std::fopen((g_path + ".old").c_str(), "wb") : nullptr;
    char b[4096];
    for (size_t n; o && (n = std::fread(b, 1, sizeof b, f)) > 0;) std::fwrite(b, 1, n, o);
    if (o) std::fclose(o);
    if (f) std::fclose(f);
    if (o) Log("kept %s.old, as the version before wrote it", g_path.c_str());
}

}  // namespace

void Load() {
    if (const char* p = std::getenv("XSG_CONFIG"); p && *p) g_path = p;   // the one environment variable
    else g_path = ConfigDir() + "/settings.ini";
    std::string legacy = ConfigDir() + "/input.ini";
    int n = ReadFile(g_path);
    if (n >= 0) {
        Log("%s: %d entries", g_path.c_str(), n);
    } else {
        // First run with the menu: migrate input.ini (kept as it is) into settings.ini.
        int m = ReadFile(legacy);
        g_first = m < 0;
        if (m >= 0) {
            Log("migrating %s (%d entries) into %s", legacy.c_str(), m, g_path.c_str());
            g_dirty = true;
            g_dirty_at = std::chrono::steady_clock::now() - std::chrono::seconds(10);
        }
    }
    // [video] was renamed [display]: move its entries (an explicit [display] value wins).
    if (auto it = g_ini.find("video"); it != g_ini.end()) {
        auto old = it->second;
        KeepOld();
        g_ini.erase(it);
        g_order.erase(std::remove(g_order.begin(), g_order.end(), std::string("video")), g_order.end());
        auto& d = Sec("display");
        for (auto& [k, v] : old)
            if (!Lookup("display", k)) d[k] = v;
        Log("moved [video] to [display]");
        g_dirty = true;
        g_dirty_at = std::chrono::steady_clock::now() - std::chrono::seconds(10);
    }
    // [audio] voice was the movies' volume too: a file without [audio] movie keeps them together.
    if (const std::string* v = Lookup("audio", "voice"); v && !Lookup("audio", "movie")) {
        Set("audio.movie", *v);
        Log("[audio] movie = %s, as voice", v->c_str());
        g_dirty = true;
        g_dirty_at = std::chrono::steady_clock::now() - std::chrono::seconds(10);
    }
    // [renderer] engine = classic and native = 0|1 of older files, and the classic renderer is gone: any engine but new and ps2 is
    // new, the GS alone (native = 0) ps2 (the game reads them so too, settings.c).
    if (auto it = g_ini.find("renderer"); it != g_ini.end()) {
        auto& r = it->second;
        std::string native;
        for (auto k = r.begin(); k != r.end();)
            k = Lower(k->first) == "native" ? (native = k->second, r.erase(k)) : std::next(k);
        const std::string* e = Lookup("renderer", "engine");
        const std::string was = e ? *e : "";
        const bool known = was == "new" || was == "ps2";
        const std::string now = (!e || !known) && native == "0" ? "ps2" : e && !known ? "new" : was;
        if (!native.empty() || now != was) {
            KeepOld();
            if (now != was) Set("renderer.engine", now);
            if (const std::string* size = Lookup("renderer", "resolution"); size && *size == "exact" && was != "new") Set("renderer.resolution", "auto");   // (the default then)
            Log("[renderer] engine = %s, native = %s: engine = %s", was.c_str(), native.c_str(), now.empty() ? "new" : now.c_str());
            g_dirty = true;
            g_dirty_at = std::chrono::steady_clock::now() - std::chrono::seconds(10);
        }
    }
}

bool FirstStart() { return g_first; }

const Meta* Find(const char* key) {
    for (auto& m : kTable)
        if (!std::strcmp(m.key, key)) return &m;
    return nullptr;
}
const Meta* At(int i) { return i >= 0 && i < kN ? &kTable[i] : nullptr; }

std::string Get(const char* key) {
    std::lock_guard<std::recursive_mutex> l(g_lock);
    if (const auto h = g_held.find(key); h != g_held.end()) return h->second;
    if (const auto h = g_lowered.find(key); h != g_lowered.end()) return h->second;
    const Meta* m = Find(key);
    std::string sec, name;
    Split(key, &sec, &name);
    if (const std::string* v = Lookup(sec, name); v && !v->empty()) {
        if (!m) return *v;
        char fixed[32];
        int odd;
        const char* use = xsg_cfg_check(key, m->values, m->def, v->c_str(), fixed, sizeof fixed, &odd);
        if (odd) {
            static std::set<std::string> said;   // once a key and value, not every frame
            if (said.insert(std::string(key) + "=" + *v).second)
                Log("[%s] %s = %s is not one of %s: using %s", sec.c_str(), name.c_str(), v->c_str(), m->values, use);
        }
        return use;
    }
    return m ? m->def : "";
}

bool Has(const char* key) {
    std::lock_guard<std::recursive_mutex> l(g_lock);
    std::string sec, name;
    Split(key, &sec, &name);
    const std::string* v = Lookup(sec, name);
    return v && !v->empty();
}

const char* CStr(const char* key) {
    std::lock_guard<std::recursive_mutex> l(g_lock);
    std::string v = Get(key);
    if (v.empty()) return nullptr;
    auto& slot = g_cstr[key];
    if (slot != v) slot = v;   // callers read it at start; a later change re-points
    return slot.c_str();
}

int GetInt(const char* key) {
    std::string v = Get(key);
    char* end = nullptr;
    long r = std::strtol(v.c_str(), &end, 0);
    if (end == v.c_str()) {
        const Meta* m = Find(key);
        return m ? std::atoi(m->def) : 0;
    }
    return int(r);
}

bool ModernUi() { return Get("display.ui") != "original"; }
bool GetBool(const char* key) {
    std::string v = Get(key);
    return !v.empty() && v != "0" && v != "off" && v != "false";
}

void Set(const char* key, const std::string& value) {
    std::lock_guard<std::recursive_mutex> l(g_lock);
    std::string sec, name;
    Split(key, &sec, &name);
    auto& s = Sec(sec);
    for (auto it = s.begin(); it != s.end();)
        it = Lower(it->first) == Lower(name) ? s.erase(it) : std::next(it);
    s[name] = value;
    g_lowered.erase(key);
    g_version++;
    g_dirty = true;
    g_dirty_at = std::chrono::steady_clock::now();
}

void Hold(const char* key, const std::string& value) {
    std::lock_guard<std::recursive_mutex> l(g_lock);
    g_held[key] = value;
    g_version++;
}

void Lower(const char* key, const std::string& value) {
    std::lock_guard<std::recursive_mutex> l(g_lock);
    g_lowered[key] = value;
    g_version++;
}

unsigned Version() { return g_version; }

std::map<std::string, std::string>& Raw(const char* section) {   // (the bindings: nobody else reads those)
    std::lock_guard<std::recursive_mutex> l(g_lock);
    return Sec(section);
}

void RawChanged() {
    g_version++;
    g_dirty = true;
    g_dirty_at = std::chrono::steady_clock::now();
}

std::string Path() { return g_path; }

bool SaveNow() {
    g_dirty = false;
    std::string dir = g_path.substr(0, g_path.rfind('/'));
    if (!dir.empty() && dir != g_path) {
        for (size_t i = 1; i <= dir.size(); ++i)
            if (i == dir.size() || dir[i] == '/') ::mkdir(dir.substr(0, i).c_str(), 0755);
    }
    std::string tmp = g_path + ".tmp";
    // the change stays to be written: the next try in a few seconds, not in every frame (a held file waits in rename)
    const auto failed = [&tmp] {
        static bool said;
        if (!said) Log("cannot write %s; the old one is kept, and it is tried again", g_path.c_str());
        said = true;
        if (!g_failing) g_failing = g_tell = true;
        std::remove(tmp.c_str());
        g_dirty = true, g_retry_at = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        return false;
    };
    FILE* f = std::fopen(tmp.c_str(), "w");
    if (!f) return failed();
    std::fprintf(f, "# Xenosaga Episode I PC port settings (written by the in-game menu, F1).\n"
                    "# The only environment variable is XSG_CONFIG (another settings file).  See port/docs/MENU.md.\n");
    static const char* kOrder[] = {"display", "renderer", "game", "audio", "gamepad", "overlay", "keyboard", "debug"};
    std::vector<std::string> order(std::begin(kOrder), std::end(kOrder));
    for (auto& s : g_order)
        if (std::find(order.begin(), order.end(), s) == order.end()) order.push_back(s);
    for (auto& s : order) {
        auto it = g_ini.find(s);
        if (it == g_ini.end() || it->second.empty()) continue;
        std::fprintf(f, "\n[%s]\n", s.c_str());
        for (auto& [k, v] : it->second) std::fprintf(f, "%s = %s\n", k.c_str(), v.c_str());
    }
    // onto the disk before it replaces the old one: a power cut then leaves the one or the other, never an empty file
#ifdef _WIN32
    const bool synced = std::fflush(f) == 0 && !std::ferror(f) && _commit(_fileno(f)) == 0;
#else
    const bool synced = std::fflush(f) == 0 && !std::ferror(f) && fsync(fileno(f)) == 0;
#endif
    if (!(std::fclose(f) == 0 && synced && std::rename(tmp.c_str(), g_path.c_str()) == 0)) return failed();
    Log("saved %s", g_path.c_str());
    g_failing = g_tell = false;
    return true;
}

bool WriteFailed() {
    const bool tell = g_tell;
    g_tell = false;
    return tell;
}

bool SaveTick(bool force) {
    if (!g_dirty) return false;
    if (!force && std::chrono::steady_clock::now() < g_retry_at) return true;   // (forced: on closing the menu and on quitting)
    if (force || std::chrono::steady_clock::now() - g_dirty_at > std::chrono::milliseconds(600)) SaveNow();
    return g_dirty;
}

}  // namespace xsgcfg
