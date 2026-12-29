/*
 * The game stops because its renderer cannot start or come back (gpu_client.cpp Stop): no Vulkan driver, a card that
 * cannot do it, an xsg-gpu that crashed as often as the game starts new ones, one that ended with an error.  No window of
 * ours is left to say so, and a game started from the desktop has no console: the player gets the words in the system's
 * message box, which xsg-gpu shows without its renderer (xsg-gpu --message, port/gpu/message.cpp), with the path of a
 * report like a crash's (crash.c).  When xsg-gpu is itself what is missing, the game shows them as it can: Windows' own
 * box, or on Linux one of the desktop's programs for it.  The same words go to stderr and the log.  Headless runs
 * (tests) get no box.
 */
#include "gpu_stop.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "crash.h"
#include "xsg_settings.h"
#include "xsg_lang.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

extern "C" {
#include "xsg_rt.h"
#ifdef X32_WORLD
#include "../x32/host/x32abi.h"
#endif
}

#ifndef _WIN32
extern char** environ;
#endif

namespace xsggpu {
namespace {

const char kTitle[] = "Xenosaga Episode I Redux";

/* Lines of about 80 letters, broken at spaces: SDL's box on X11 breaks none and grew wider than a Steam Deck's screen */
std::string Wrap(const std::string& s) {
    std::string out;
    size_t col = 0, last = std::string::npos;   // last: the space in out where this line may break
    for (const char c : s) {
        out += c;
        if (c == '\n') { col = 0, last = std::string::npos; continue; }
        if (c == ' ') last = out.size() - 1;
        if (++col > 80 && last != std::string::npos) {
            out[last] = '\n';
            col = out.size() - 1 - last, last = std::string::npos;
        }
    }
    return out;
}

#ifdef _WIN32
std::wstring Wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n > 0 ? size_t(n) : 1, L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    w.resize(n > 0 ? size_t(n - 1) : 0);
    return w;
}

/* One argument as CommandLineToArgvW reads it back: backslashes before a quote doubled, the quote escaped */
void Quote(std::wstring& out, const std::wstring& a) {
    out += L'"';
    for (size_t i = 0;; ++i) {
        size_t bs = 0;
        while (i < a.size() && a[i] == L'\\') ++i, ++bs;
        if (i == a.size()) {
            out.append(bs * 2, L'\\');
            break;
        }
        out.append(a[i] == L'"' ? bs * 2 + 1 : bs, L'\\');
        out += a[i];
    }
    out += L'"';
}

bool Box(const std::string& bin, const std::string& text) {
    const std::wstring app = Wide(bin);
    std::wstring cmd;
    Quote(cmd, app), cmd += L" --message ", Quote(cmd, Wide(kTitle)), cmd += L' ', Quote(cmd, Wide(text));
    STARTUPINFOW si = {};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(app.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);   // until the player closes it: the game ends after
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return code == 0;
}

/* The box without xsg-gpu: Windows' own; the name of what showed it, or null */
const char* OwnBox(const std::string& text) {
    return MessageBoxW(nullptr, Wide(text).c_str(), Wide(kTitle).c_str(), MB_OK | MB_ICONERROR | MB_SETFOREGROUND) ? "Windows"
                                                                                                                 : nullptr;
}
#else
/* a[0] the program's path, without a shell; its exit status, -1 when it did not start or did not end by itself */
int Run(std::vector<std::string> a) {
    std::vector<char*> argv;
    for (std::string& s : a) argv.push_back(s.data());
    argv.push_back(nullptr);
    pid_t pid;
    if (posix_spawn(&pid, a[0].c_str(), nullptr, nullptr, argv.data(), environ) != 0) return -1;
    int status = 0;
    pid_t r;
    while ((r = waitpid(pid, &status, 0)) < 0 && errno == EINTR) {}   // until the player closes it: the game ends after
    return r == pid && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

bool Box(const std::string& bin, const std::string& text) { return Run({bin, "--message", kTitle, text}) == 0; }

/* A program in PATH, as a shell would find it ("": none) */
std::string InPath(const char* name) {
    const char* p = std::getenv("PATH");
    for (std::string rest = p ? p : ""; !rest.empty();) {
        const size_t colon = rest.find(':');
        std::string dir = rest.substr(0, colon);
        rest = colon == std::string::npos ? "" : rest.substr(colon + 1);
        if (!dir.empty() && access((dir += '/' + std::string(name)).c_str(), X_OK) == 0) return dir;
    }
    return "";
}

/* The box without xsg-gpu: the 64-bit game's Windows host has the system's own; on Linux the first of KDE's, GNOME's
 * dialog programs there, else a desktop notification (which does not wait); the name of what showed it, or null */
const char* OwnBox(const std::string& text) {
#ifdef X32_WORLD
    if (const int r = x32h_message_box(const_cast<char*>(kTitle), const_cast<char*>(text.c_str())); r >= 0) return r ? "Windows" : nullptr;
#endif
    static const char* const kNames[] = {"kdialog", "zenity", "notify-send"};
    static const int kSeen[] = {2, 1, 0};   // the highest status that still means shown: closed by its X (kdialog 2, zenity 1)
    const std::vector<std::string> args[] = {
        {"--title", kTitle, "--error", text},
        {"--error", "--no-markup", "--title", kTitle, "--text", text},   // (its text is Pango markup otherwise)
        {"--urgency=critical", "--app-name", kTitle, kTitle, text},
    };
    for (int i = 0; i < 3; ++i) {
        std::vector<std::string> a = {InPath(kNames[i])};
        if (a[0].empty()) continue;
        a.insert(a.end(), args[i].begin(), args[i].end());
        if (const int r = Run(std::move(a)); r >= 0 && r <= kSeen[i]) return kNames[i];
    }
    return nullptr;
}
#endif

}  // namespace

const char kWritten[] = N_("A report was written:");
const char kUnwritten[] = N_("No report could be written; the log has what happened.");

void Tell(const char* why, const std::string& bin) {
    const char* report = xsg_crash_stop(why);   // (its head goes to the log: "[fatal] the game stopped ...")
    {   // the log in English
        const std::string where = report ? std::string(kWritten) + "\n" + report : kUnwritten;
        if (xsg_log_fp != stderr) std::fprintf(stderr, "%s stopped.\n%s\n\n%s\n", kTitle, why, where.c_str());
    }
    if (xsg_cfg_on("debug.headless")) return;
    xsg_lang_poll();   // the box in the player's language ([display] language), if the game had not read it yet
    why = _(why);      // (a reason from xsg-gpu that is not one of the marked texts stays English)
    const std::string where = report ? std::string(_(kWritten)) + "\n" + report : _(kUnwritten);
    const std::string send = report ? _("To tell the developers about this, send this file with a few words on what you did.") : "";
    const std::string text = std::string(why) + "\n\n" + where + (report ? "\n\n" + send : "");
    // (the sentences only: a path may have spaces, and broken there it is no longer one)
    if (Box(bin, Wrap(why) + "\n\n" + where + (report ? "\n\n" + Wrap(send) : ""))) {
        xsg_logf("[gpu] the message box: shown, closed\n");
        return;
    }
    const char* own = OwnBox(text);   // (xsg-gpu missing, or it could not show one; these wrap the lines themselves)
    xsg_logf("[gpu] the message box: %s%s\n", own ? "shown by " : "could not be shown", own ? own : "");
}

}  // namespace xsggpu
