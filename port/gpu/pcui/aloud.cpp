/* Reading the interface aloud: what is said, and the voices of Linux and Windows (the Mac's: aloud_mac.mm).  See aloud.h. */
#include "aloud.h"

#include "../menu/cfg.h"
#include "pm.h"
#include "xsg_lang.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <ole2.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

namespace pcui {

/* ------------------------------------------------------------- the voice
   Each system's is opened on the voice's thread the first time something is said, never before. */
namespace {

/* rate: percent of the voice's usual pace; lang: "en", "de", ... ([display] language) */
struct Voice {
    bool Open(std::string* what);
    void Say(const std::string& s, bool cut);
    void Set(int rate, const std::string& lang);
    void Stop();
    void Mute();               // the test's ([debug] speech_log 2): it speaks, and nobody hears it
    bool Speaks();             // the last line was taken and is being said
};

#if defined(__APPLE__)
}  // namespace
/* aloud_mac.mm */
bool MacVoiceOpen(std::string* what);
void MacVoiceSay(const std::string& s, bool cut);
void MacVoiceSet(int rate, const std::string& lang);
void MacVoiceStop();
void MacVoiceMute();
bool MacVoiceSpeaks();
namespace {
bool Voice::Open(std::string* what) { return MacVoiceOpen(what); }
void Voice::Say(const std::string& s, bool cut) { MacVoiceSay(s, cut); }
void Voice::Set(int rate, const std::string& lang) { MacVoiceSet(rate, lang); }
void Voice::Stop() { MacVoiceStop(); }
void Voice::Mute() { MacVoiceMute(); }
bool Voice::Speaks() { return MacVoiceSpeaks(); }

#elif defined(_WIN32)
/* A running screen reader that can be asked without a library of its own (JAWS, by its COM object), else SAPI 5's voice.  Both
   are reached by name (IDispatch): no SAPI header or library is needed, and nothing is loaded before the first line. */
struct Com {
    IDispatch* d = nullptr;
    bool Create(const wchar_t* progid) {
        CLSID id;
        return SUCCEEDED(CLSIDFromProgID(progid, &id)) && SUCCEEDED(CoCreateInstance(id, nullptr, CLSCTX_ALL, IID_IDispatch, reinterpret_cast<void**>(&d)));
    }
    /* A method or a property; args in their order (Invoke takes them last to first) */
    bool Call(const wchar_t* name, WORD how, VARIANT* args, UINT n, VARIANT* out = nullptr) {
        if (!d) return false;
        DISPID id;
        LPOLESTR nm = const_cast<LPOLESTR>(name);
        if (FAILED(d->GetIDsOfNames(IID_NULL, &nm, 1, LOCALE_USER_DEFAULT, &id))) return false;
        std::vector<VARIANT> rev(args, args + n);
        std::reverse(rev.begin(), rev.end());
        DISPID put = DISPID_PROPERTYPUT;
        DISPPARAMS p{rev.data(), nullptr, n, 0};
        if (how & (DISPATCH_PROPERTYPUT | DISPATCH_PROPERTYPUTREF)) p.rgdispidNamedArgs = &put, p.cNamedArgs = 1;
        return SUCCEEDED(d->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, how, &p, out, nullptr, nullptr));
    }
};
struct Bstr {
    VARIANT v;
    explicit Bstr(const std::string& s) {
        VariantInit(&v);
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        std::wstring w(size_t(std::max(n, 1)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
        v.vt = VT_BSTR, v.bstrVal = SysAllocString(w.c_str());
    }
    ~Bstr() { VariantClear(&v); }
};
VARIANT Long(long n) { VARIANT v; VariantInit(&v); v.vt = VT_I4; v.lVal = n; return v; }

Com g_jaws, g_sapi;
std::string g_lang_set;

bool JawsRuns() {
    BOOL reader = FALSE;
    return SystemParametersInfoW(SPI_GETSCREENREADER, 0, &reader, 0) && reader && FindWindowW(L"JFWUI2", nullptr);
}

bool Voice::Open(std::string* what) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);   // this thread waits for lines, not for window messages
    if (JawsRuns() && g_jaws.Create(L"FreedomSci.JawsApi")) *what = "JAWS";
    if (!g_sapi.Create(L"SAPI.SpVoice")) {
        if (g_jaws.d) return true;
        *what = "no SAPI voice on this system";
        return false;
    }
    *what = g_jaws.d ? "JAWS, else SAPI 5" : "SAPI 5";
    return true;
}
void Voice::Say(const std::string& s, bool cut) {
    if (g_jaws.d && JawsRuns()) {
        Bstr text(s);
        VARIANT a[2] = {text.v, {}}, ok;
        VariantInit(&a[1]), a[1].vt = VT_BOOL, a[1].boolVal = cut ? VARIANT_TRUE : VARIANT_FALSE;
        VariantInit(&ok);
        if (g_jaws.Call(L"SayString", DISPATCH_METHOD, a, 2, &ok) && ok.vt == VT_BOOL && ok.boolVal) return;
    }
    Bstr text(s);
    VARIANT a[2] = {text.v, Long(cut ? 1 | 2 : 1)};   // SVSFlagsAsync, SVSFPurgeBeforeSpeak
    g_sapi.Call(L"Speak", DISPATCH_METHOD, a, 2);
}
void Voice::Set(int rate, const std::string& lang) {
    VARIANT r = Long(std::lround(std::clamp(10 * std::log(rate / 100.0) / std::log(3.0), -10.0, 10.0)));   // SAPI: 10 is about three times as fast
    g_sapi.Call(L"Rate", DISPATCH_PROPERTYPUT, &r, 1);
    if (lang == g_lang_set) return;
    g_lang_set = lang;
    const int n = MultiByteToWideChar(CP_UTF8, 0, lang.c_str(), -1, nullptr, 0);
    std::wstring w(size_t(std::max(n, 1)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, lang.c_str(), -1, w.data(), n);
    const LCID id = LocaleNameToLCID(w.c_str(), 0);
    if (!id) return;
    char want[32];
    std::snprintf(want, sizeof want, "Language=%x", unsigned(LANGIDFROMLCID(id)));
    Bstr need(want), none("");
    VARIANT a[2] = {need.v, none.v}, list;
    VariantInit(&list);
    if (!g_sapi.Call(L"GetVoices", DISPATCH_METHOD, a, 2, &list) || list.vt != VT_DISPATCH || !list.pdispVal) {
        // a language without a voice of its own: the system's voice says it
        return;
    }
    Com tokens{list.pdispVal};
    VARIANT count, first, at = Long(0);
    VariantInit(&count), VariantInit(&first);
    if (tokens.Call(L"Count", DISPATCH_PROPERTYGET, nullptr, 0, &count) && count.vt == VT_I4 && count.lVal > 0 &&
        tokens.Call(L"Item", DISPATCH_METHOD, &at, 1, &first) && first.vt == VT_DISPATCH)
        g_sapi.Call(L"Voice", DISPATCH_PROPERTYPUTREF, &first, 1);
    VariantClear(&first);
    VariantClear(&list);
}
void Voice::Stop() {
    if (g_jaws.d && JawsRuns()) g_jaws.Call(L"StopSpeech", DISPATCH_METHOD, nullptr, 0);
    Bstr none("");
    VARIANT a[2] = {none.v, Long(1 | 2)};
    g_sapi.Call(L"Speak", DISPATCH_METHOD, a, 2);
}
/* Into memory instead of a sound device: nothing can be heard, and the voice is seen to speak in a session without sound too */
Com g_memory;
double g_spoken = 0;   // how much was in it at the last look
void Voice::Mute() {
    VARIANT none = Long(0), out;
    g_sapi.Call(L"Volume", DISPATCH_PROPERTYPUT, &none, 1);
    if (!g_memory.Create(L"SAPI.SpMemoryStream")) return;
    VariantInit(&out), out.vt = VT_DISPATCH, out.pdispVal = g_memory.d;
    g_sapi.Call(L"AudioOutputStream", DISPATCH_PROPERTYPUTREF, &out, 1);
}
bool Voice::Speaks() {
    VARIANT from[2] = {Long(0), Long(1)}, at, bytes;   // SSFMRelativeToCurrentPosition: where the voice writes
    VariantInit(&at), VariantInit(&bytes);
    if (!g_memory.Call(L"Seek", DISPATCH_METHOD, from, 2, &at) || FAILED(VariantChangeType(&bytes, &at, 0, VT_R8))) return false;
    const bool speaks = bytes.dblVal > g_spoken;
    g_spoken = bytes.dblVal;
    return speaks;
}

#elif defined(__linux__)
/* speech-dispatcher, which Orca speaks through too: the system's libspeechd.so.2, opened when the first line is said.  Its few
   functions are declared here, so that no header of it is needed to build. */
struct SPDConnection;
enum { kSpdText = 3 };          // SPD_TEXT
enum { kSpdModeSingle = 0 };    // SPD_MODE_SINGLE
struct Spd {
    SPDConnection* (*open)(const char*, const char*, const char*, int) = nullptr;
    int (*say)(SPDConnection*, int, const char*) = nullptr;
    int (*cancel)(SPDConnection*) = nullptr;
    int (*rate)(SPDConnection*, int) = nullptr;
    int (*language)(SPDConnection*, const char*) = nullptr;
    int (*volume)(SPDConnection*, int) = nullptr;
    int last = -1;             // the last line's number, -1: it was not taken
    SPDConnection* c = nullptr;
} g_spd;

bool Voice::Open(std::string* what) {
    void* so = dlopen("libspeechd.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!so) { *what = "no speech-dispatcher (libspeechd.so.2) on this system"; return false; }
    Spd s;
#define XSG_SPD(f, name) (s.f = reinterpret_cast<decltype(s.f)>(dlsym(so, name)))
    if (!(XSG_SPD(open, "spd_open") && XSG_SPD(say, "spd_say") && XSG_SPD(cancel, "spd_cancel") && XSG_SPD(rate, "spd_set_voice_rate") &&
          XSG_SPD(language, "spd_set_language"))) {
        *what = "libspeechd.so.2 lacks spd_* functions";
        return false;
    }
    XSG_SPD(volume, "spd_set_volume");
#undef XSG_SPD
    s.c = s.open("xsg", "menus", nullptr, kSpdModeSingle);
    if (!s.c) { *what = "speech-dispatcher did not answer"; return false; }
    g_spd = s;
    *what = "speech-dispatcher";
    return true;
}
void Voice::Say(const std::string& s, bool cut) {
    if (cut) g_spd.cancel(g_spd.c);
    g_spd.last = g_spd.say(g_spd.c, kSpdText, s.c_str());
}
void Voice::Set(int rate, const std::string& lang) {
    // speech-dispatcher: -100 .. 100, 0 the voice's own pace, 100 about three times it
    g_spd.rate(g_spd.c, int(std::lround(std::clamp(100 * std::log(rate / 100.0) / std::log(3.0), -100.0, 100.0))));
    g_spd.language(g_spd.c, lang.c_str());
}
void Voice::Stop() { g_spd.cancel(g_spd.c); }
void Voice::Mute() { if (g_spd.volume) g_spd.volume(g_spd.c, -100); }
bool Voice::Speaks() { return g_spd.last >= 0; }

#else
bool Voice::Open(std::string* what) { *what = "no voice on this system"; return false; }
void Voice::Say(const std::string&, bool) {}
void Voice::Set(int, const std::string&) {}
void Voice::Stop() {}
void Voice::Mute() {}
bool Voice::Speaks() { return false; }
#endif

/* The voice's thread: it takes what is to be said in its order; a line that cuts off drops what still waits before it. */
struct Job { std::string s; bool cut = true, stop = false; int rate = 100; std::string lang; };
struct {
    std::mutex m;
    std::condition_variable cv;
    std::deque<Job> q;
    bool started = false;
    bool mute = false;         // asked, and no voice answered
} g_v;

void VoiceRun() {
    Voice v;
    std::string what;
    const bool ok = v.Open(&what);
    {
        std::lock_guard<std::mutex> lk(g_v.m);
        g_v.mute = !ok;
    }
    std::fprintf(stderr, "[aloud] voice: %s\n", what.c_str());
    const bool test = xsgcfg::GetInt("debug.speech_log") == 2;
    if (ok && test) v.Mute();
    int rate = -1;
    std::string lang;
    for (;;) {
        Job j;
        {
            std::unique_lock<std::mutex> lk(g_v.m);
            g_v.cv.wait(lk, [] { return !g_v.q.empty(); });
            j = std::move(g_v.q.front());
            g_v.q.pop_front();
        }
        if (!ok) continue;
        if (j.rate != rate || j.lang != lang) rate = j.rate, lang = j.lang, v.Set(rate, lang);
        if (j.stop) v.Stop();
        else v.Say(j.s, j.cut);
        if (test && !j.stop) {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));   // a voice needs a moment to begin
            std::fprintf(stderr, "[aloud] the voice %s: %s\n", v.Speaks() ? "speaks" : "is silent", j.s.c_str());
        }
    }
}

void Send(Job j) {
    std::lock_guard<std::mutex> lk(g_v.m);
    if (!g_v.started) {
        g_v.started = true;
        std::thread(VoiceRun).detach();   // it lives as long as xsg-gpu; nothing waits for it
    }
    if (j.cut || j.stop) g_v.q.clear();
    j.rate = std::clamp(xsgcfg::GetInt("audio.speech_rate"), 50, 300);
    j.lang = xsg_lang_code();
    g_v.q.push_back(std::move(j));
    g_v.cv.notify_one();
}

/* ------------------------------------------------------------- what is said */
struct Piece { R r; std::string s; };
struct Shown {
    std::vector<Piece> text;
    bool focus = false;
    R at;                      // the last focus
    size_t from = 0;           // its texts: those drawn after it began (Slab), or since the one before (Frame, drawn after them)
    bool off = false;
    struct L { int sel, n; R area; };
    std::vector<L> list;
    std::vector<std::string> page, now;
    std::string why, help;
};
Shown g_s;                     // this frame's, as it is drawn
bool g_on;
bool g_bye;                    // turned off by its key: what says so is not cut off
int g_quiet;
double g_now;

std::vector<std::string> g_pages;                // to be said before the next focus
std::string g_cand;                              // the focus' line as it stands, and since when
double g_cand_t = -10;
std::vector<std::string> g_said;                 // the last focus said: its parts, its place in the list
std::string g_said_pos;
std::string g_help;                              // its help, said at g_help_t unless something comes first
double g_help_t = -1;
std::string g_last_now;
double g_last_now_t = -10;

void Log(const std::string& s) {
    if (xsgcfg::GetInt("debug.speech_log") > 0) std::fprintf(stderr, "[aloud] %9.3f %s\n", g_now, s.c_str());
}
void Speak(const std::string& s, bool cut) {
    if (s.empty()) return;
    Log(cut ? s : "+ " + s);
    Send(Job{s, cut});
}

bool Inside(const R& box, const R& r) {
    const float x = r.cx(), y = r.cy();
    return x >= box.x - 2 && x <= box.r() + 2 && y >= box.y - 2 && y <= box.b() + 2;
}

std::string Trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\n')) s.pop_back();
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\n')) ++a;
    return s.substr(a);
}

std::string Join(const std::vector<std::string>& v, const char* sep) {
    std::string out;
    for (const std::string& s : v) {
        if (s.empty()) continue;
        if (!out.empty()) {
            size_t e = out.size();   // a sentence may end inside its quote or bracket: ".)"
            while (e > 1 && (out[e - 1] == ')' || out[e - 1] == '"')) --e;
            const char last = out[e - 1];
            out += last == '.' || last == '?' || last == '!' || last == ':' ? std::string(" ") : std::string(sep);
        }
        out += s;
    }
    return out;
}

bool Figure(const std::string& s) {   // "1,200", "35%", "+12"
    bool digit = false;
    for (const char c : s) {
        if (c >= '0' && c <= '9') digit = true;
        else if (!std::strchr(",.%+-", c)) return false;
    }
    return digit;
}
bool Unit(const std::string& s) {     // what a figure counts, written short beside it: "AP", "EP", "G"
    if (s.empty() || s.size() > 3) return false;
    for (const char c : s) if (c < 'A' || c > 'Z') return false;
    return true;
}

/* What the last frame drew: its focus' parts, and where in a list it is */
void Read(const Shown& s, std::vector<std::string>* parts, std::string* pos) {
    if (!s.focus) return;
    const Piece* last = nullptr;
    for (size_t i = s.from; i < s.text.size(); ++i) {
        const Piece& p = s.text[i];
        if (!Inside(s.at, p.r)) continue;
        std::string w = Trim(Spoken(p.s.c_str()));
        if (w.empty() || (!parts->empty() && parts->back() == w)) continue;
        std::string& before = parts->empty() ? w : parts->back();
        // a figure and its most are drawn right-aligned, the most first: "/ 80", then "80" to its left
        if (last && Figure(w) && before.size() > 2 && !before.compare(0, 2, "/ ") && p.r.x < last->r.x && std::fabs(p.r.cy() - last->r.cy()) < 9) {
            before = TS("%s of %s", w.c_str(), before.c_str() + 2);   // TR: read aloud: a figure of its most, "80 of 120" (HP)
            continue;
        }
        // a figure and what it counts beside it, on its right, in whichever order they were drawn: "4 AP"
        if (last && std::fabs(p.r.cy() - last->r.cy()) < 9 && ((Unit(w) && Figure(before) && p.r.x > last->r.x) || (Figure(w) && Unit(before) && p.r.x < last->r.x))) {
            before = Unit(w) ? before + " " + w : w + " " + before;
            continue;
        }
        parts->push_back(std::move(w));
        last = &p;
    }
    for (const Shown::L& l : s.list)
        if (Inside(l.area, s.at) && l.n > 1) *pos = TS("%d of %d", l.sel + 1, l.n);   // TR: where the focus is in a list: "3 of 12"
}

}  // namespace

bool AloudOn() { return g_on; }

void AloudText(const R& r, const char* s) {
    if (g_on && !g_quiet && s && *s) g_s.text.push_back({r, s});
}
void AloudStandIn(const R& r) {
    if (g_on && !g_s.focus) AloudFocus(r);
}

void AloudFocus(const R& r) {
    if (!g_on) return;
    g_s.from = g_s.focus && r.x == g_s.at.x && r.y == g_s.at.y ? g_s.from : g_s.text.size();
    g_s.focus = true, g_s.at = r, g_s.off = false, g_s.why.clear(), g_s.help.clear();
}
void AloudFrameFocus(const R& r) {   // Frame: drawn after what it frames
    if (!g_on) return;
    const size_t from = g_s.focus ? g_s.from : 0;
    AloudFocus(r);
    g_s.from = from;
}
void AloudOff() { if (g_on && g_s.focus) g_s.off = true; }
void AloudList(int sel, int n, const R& area) { if (g_on) g_s.list.push_back({sel, n, area}); }
void AloudQuiet(bool on) { g_quiet += on ? 1 : -1; }
void AloudOver() {
    if (!g_on) return;
    g_s.list.clear();
    g_s.focus = false, g_s.from = g_s.text.size();
}
std::string AloudJoin(const std::vector<std::string>& v) { return Join(v, ". "); }
void AloudPage(const std::string& s) { if (g_on && !s.empty()) g_s.page.push_back(Trim(Spoken(s.c_str()))); }
void AloudWhy(const std::string& s) { if (g_on) g_s.why = Trim(Spoken(s.c_str())); }
void AloudHelp(const std::string& s) { if (g_on) g_s.help = Trim(Spoken(s.c_str())); }
void AloudNow(const std::string& s) { if (g_on && !s.empty()) g_s.now.push_back(Trim(Spoken(s.c_str()))); }

void AloudToggle() {
    const bool on = !xsgcfg::GetBool("audio.read_aloud");
    xsgcfg::Set("audio.read_aloud", on ? "1" : "0");
    if (on) g_pages.push_back(_("Reading aloud is on."));
    else g_bye = true, Speak(_("Reading aloud is off."), true);
}

bool AloudMute() {
    std::lock_guard<std::mutex> lk(g_v.m);
    return g_v.mute;
}

void AloudFrame(double now) {
    const bool was = g_on;
    g_on = xsgcfg::GetBool("audio.read_aloud");
    g_now = now;
    if (!g_on) {
        if (was && !g_bye) Send(Job{"", true, true});
        g_bye = false;
        g_s = Shown();
        g_pages.clear(), g_said.clear(), g_cand.clear(), g_help_t = -1;
        return;
    }
    const Shown s = std::move(g_s);
    g_s = Shown();
    static double last = -10;
    if (now - last > 0.5) g_said.clear();   // nothing was drawn for a while: what has the focus now is said again
    last = now;
    if (!was) return;          // the frame before was drawn with it off: nothing was collected

    // a page that tells it opened on two frames running (a tab and the section it brings) is said once
    static std::vector<std::pair<std::string, double>> told;
    told.erase(std::remove_if(told.begin(), told.end(), [&](const auto& t) { return now - t.second > 0.5; }), told.end());
    for (const std::string& p : s.page)
        if (std::find(g_pages.begin(), g_pages.end(), p) == g_pages.end() &&
            std::none_of(told.begin(), told.end(), [&](const auto& t) { return t.first == p; }))
            g_pages.push_back(p);
    std::vector<std::string> now_said;
    for (const std::string& n : s.now)        // the same notice again at once is not said twice
        if (n != g_last_now || now - g_last_now_t > 2) now_said.push_back(n), g_last_now = n, g_last_now_t = now;

    std::vector<std::string> parts;
    std::string pos;
    Read(s, &parts, &pos);
    if (s.off && !s.why.empty()) parts.erase(std::remove(parts.begin(), parts.end(), s.why), parts.end());   // said once, as why
    std::string line = Join(parts, ", ");
    if (s.off) line = Join({Join({line, _("unavailable")}, ", "), s.why}, ". ");   // and why, which is a sentence
    const std::string whole = Join({line, pos}, ", ");

    // what stands still for a tenth of a second is said: figures that count up, a list that is scrolled through, are not
    if (whole != g_cand) g_cand = whole, g_cand_t = now;
    const bool settled = now - g_cand_t >= 0.1;
    const bool fresh = !parts.empty() && (parts != g_said || pos != g_said_pos);
    std::string say = Join(now_said, ". ");
    if (settled && (fresh || !g_pages.empty())) {
        std::string focus = whole;
        if (g_pages.empty() && !g_said.empty() && !parts.empty() && parts[0] == g_said[0] && pos == g_said_pos && parts.size() == g_said.size()) {
            std::vector<std::string> changed;   // the same row: only its new value
            for (size_t i = 1; i < parts.size(); ++i)
                if (parts[i] != g_said[i]) changed.push_back(parts[i]);
            if (!changed.empty()) focus = Join(changed, ", ");
        }
        say = Join({say, Join(g_pages, ". "), parts.empty() ? std::string() : focus}, ". ");
        for (const std::string& p : g_pages) told.emplace_back(p, now);
        g_pages.clear();
        if (!parts.empty()) g_said = parts, g_said_pos = pos;
        g_help = s.help;
        g_help_t = now + 0.6;
    } else if (!say.empty()) {
        g_help_t = -1;         // a notice in between: the help is not said after it
    }
    if (!s.focus && settled) g_said.clear();     // nothing has the focus: the same thing is said again when it has it
    if (!say.empty()) {
        Speak(say, true);
        return;
    }
    if (g_help_t > 0 && now >= g_help_t) {
        g_help_t = -1;
        if (!g_help.empty() && whole == g_cand) Speak(g_help, false);
    }
}

std::string Spoken(const char* s) {
    std::string out;
    for (const char* p = s ? s : ""; *p;) {
        const auto* u = reinterpret_cast<const unsigned char*>(p);
        unsigned cp = 0;
        int len = 1;
        if (u[0] >= 0xE0 && u[0] < 0xF0 && u[1] && u[2]) cp = unsigned(u[0] & 15) << 12 | unsigned(u[1] & 63) << 6 | (u[2] & 63), len = 3;
        if (cp >= PM_GLYPH_CIRCLE && cp <= PM_GLYPH_LAST) {
            const std::string w = PromptWord(int(cp));
            if (!w.empty()) {
                if (!out.empty() && out.back() != ' ') out += ' ';
                out += w;
                if (p[len] && !std::strchr(" .,;:!?)", p[len])) out += ' ';
            }
        } else if (cp >= 0x2190 && cp <= 0x2193) {
            // an arrow drawn as a key: the direction (not "Left" as in what is left over)
            const char* const way[] = {C_("direction", "Left"), C_("direction", "Up"), C_("direction", "Right"), C_("direction", "Down")};
            if (!out.empty() && out.back() != ' ') out += ' ';
            out += way[cp - 0x2190];
        } else if (cp == 0x2022) {
            // a password's dots are not read
        } else {
            out.append(p, size_t(len));
        }
        p += len;
    }
    std::string tidy;          // line breaks and runs of spaces, as one space
    for (char c : out) {
        if (c == '\n' || c == '\t') c = ' ';
        if (c != ' ' || (!tidy.empty() && tidy.back() != ' ')) tidy += c;
    }
    // a count drawn as "1 / 226": "1 of 226"
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    for (size_t at = tidy.find('/'); at != std::string::npos; at = tidy.find('/', at + 1)) {
        size_t a1 = at, b0 = at + 1;
        while (a1 > 0 && tidy[a1 - 1] == ' ') --a1;
        while (b0 < tidy.size() && tidy[b0] == ' ') ++b0;
        if (a1 == 0 || b0 >= tidy.size() || !digit(tidy[a1 - 1]) || !digit(tidy[b0])) continue;
        size_t a0 = a1, b1 = b0;
        while (a0 > 0 && (digit(tidy[a0 - 1]) || tidy[a0 - 1] == ',')) --a0;
        while (b1 < tidy.size() && (digit(tidy[b1]) || tidy[b1] == ',')) ++b1;
        const std::string of = TS("%s of %s", tidy.substr(a0, a1 - a0).c_str(), tidy.substr(b0, b1 - b0).c_str());
        tidy.replace(a0, b1 - a0, of);
        at = a0 + of.size() - 1;
    }
    return tidy;
}

}  // namespace pcui
