/* The system's file dialogs.  See file_dialog.h. */
#include "file_dialog.h"

#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <sys/stat.h>

#include "../menu/cfg.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

namespace pcui {
namespace {

#ifdef XSG_GPU_SDL
SDL_Window* g_win;
#endif
bool g_up;
FileDone g_done;
std::vector<FileKind> g_kinds;      // SDL reads the filters until the dialog has closed

std::mutex g_m;                     // the callback may come on a thread of SDL's
bool g_answered;
std::string g_path, g_error;

bool IsDir(const std::string& p) {
    struct stat st;
    return !p.empty() && ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
void TrimSeparator(std::string* p) {   // the CRT's stat() refuses "C:\\dir\\"
    while (p->size() > 1 && (p->back() == '/' || p->back() == '\\') && (*p)[p->size() - 2] != ':') p->pop_back();
}

std::string StartFolder(const std::string& start) {
    std::string d = start;
    TrimSeparator(&d);
    if (!IsDir(d)) {
        const size_t sl = d.find_last_of("/\\");
        d = sl == std::string::npos ? "" : d.substr(0, sl);
        TrimSeparator(&d);
    }
    if (!IsDir(d)) {
#ifdef _WIN32
        d = XsgWinDir("USERPROFILE");
#else
        const char* h = std::getenv("HOME");
        d = h ? h : "";
#endif
    }
    if (!IsDir(d)) return "";
#ifdef _WIN32
    for (char& c : d) if (c == '/') c = '\\';   // the common dialog takes "C:\dir\" as a folder, "C:/dir/" as a file name
    if (d.back() != '\\') d += '\\';
#else
    if (d.back() != '/') d += '/';
#endif
    return d;
}

#ifdef XSG_GPU_SDL
void SDLCALL Answer(void*, const char* const* files, int) {
    std::lock_guard<std::mutex> l(g_m);
    g_answered = true;
    g_path = files && files[0] ? files[0] : "";
    g_error = files ? "" : SDL_GetError();
}
#endif

}  // namespace

bool AskFile(FileAsk what, const std::vector<FileKind>& kinds, const std::string& start, FileDone done) {
    if (g_up) return false;
    if (xsgcfg::GetBool("debug.headless")) {   // a test's click: the dialog (on Linux the portal's) would open on the desktop
        std::fprintf(stderr, "[xsg-gpu] headless: no file dialog\n");
        return false;
    }
#ifdef XSG_GPU_SDL
    static std::vector<SDL_DialogFileFilter> filters;
    static std::string from;
    g_kinds = kinds;
    filters.clear();
    for (const FileKind& k : g_kinds) filters.push_back({k.name.c_str(), k.patterns.c_str()});
    from = StartFolder(start);
    g_done = std::move(done);
    g_up = true;
    const char* at = from.empty() ? nullptr : from.c_str();
    if (what == FileAsk::kFolder) SDL_ShowOpenFolderDialog(Answer, nullptr, g_win, at, false);
    else if (what == FileAsk::kSave) SDL_ShowSaveFileDialog(Answer, nullptr, g_win, filters.data(), int(filters.size()), at);
    else SDL_ShowOpenFileDialog(Answer, nullptr, g_win, filters.data(), int(filters.size()), at, false);
    return true;
#else
    (void)what, (void)kinds, (void)start, (void)done;
    return false;
#endif
}

bool FileDialogUp() { return g_up; }

void FileDialogInit(SDL_Window* win) {
#ifdef XSG_GPU_SDL
    g_win = win;
#else
    (void)win;
#endif
}

void FileDialogPoll() {
    std::string path, error;
    {
        std::lock_guard<std::mutex> l(g_m);
        if (!g_answered) return;
        g_answered = false;
        path.swap(g_path);
        error.swap(g_error);
    }
    g_up = false;
    FileDone done = std::move(g_done);
    g_done = nullptr;
    if (done) done(path, error);
}

}  // namespace pcui
