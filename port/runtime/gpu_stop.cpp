/*
 * The game stops because its renderer cannot start or come back (gpu_client.cpp Stop): no Vulkan driver, a card that
 * cannot do it, an xsg-gpu that crashed as often as the game starts new ones, one that ended with an error.  No window of
 * ours is left to say so, and a game started from the desktop has no console: the player gets the words in the system's
 * message box, which xsg-gpu shows without its renderer (xsg-gpu --message, port/gpu/message.cpp), with the path of a
 * report like a crash's (crash.c).  The same words go to stderr and the log.  Headless runs (tests) get no box.
 */
#include "gpu_stop.h"

#include <cerrno>
#include <cstdio>
#include <string>

#include "crash.h"
#include "xsg_settings.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#endif

extern "C" {
#include "xsg_rt.h"
}

#ifndef _WIN32
extern char** environ;
#endif

namespace xsggpu {
namespace {

const char kTitle[] = "Xenosaga Episode I";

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
#else
bool Box(const std::string& bin, const std::string& text) {
    std::string a0 = bin, a1 = "--message", a2 = kTitle, a3 = text;
    char* argv[] = {a0.data(), a1.data(), a2.data(), a3.data(), nullptr};
    pid_t pid;
    if (posix_spawn(&pid, bin.c_str(), nullptr, nullptr, argv, environ) != 0) return false;
    int status = 0;
    pid_t r;
    while ((r = waitpid(pid, &status, 0)) < 0 && errno == EINTR) {}   // until the player closes it: the game ends after
    return r == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
#endif

}  // namespace

void Tell(const char* why, const std::string& bin) {
    const char* report = xsg_crash_stop(why);   // (its head goes to the log: "[fatal] the game stopped ...")
    std::string text = std::string(why) + "\n\n";
    text += report ? std::string("A report was written:\n") + report +
                         "\n\nTo tell the developers about this, send this file with a few words on what you did."
                   : std::string("No report could be written; the log has what happened.");
    if (xsg_log_fp != stderr) std::fprintf(stderr, "%s stopped.\n%s\n", kTitle, text.c_str());
    if (xsg_cfg_on("debug.headless")) return;
    xsg_logf("[gpu] the message box: %s\n", Box(bin, Wrap(text)) ? "shown, closed" : "could not be shown");
}

}  // namespace xsggpu
