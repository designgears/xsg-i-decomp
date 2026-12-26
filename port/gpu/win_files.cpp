/*
 * Windows port (port/docs/WINDOWS.md): the file helpers xsg_win_compat.h declares, kept out of
 * that header so <windows.h> and <shlobj.h> are not pulled into every source of xsg-gpu.
 */
#include <windows.h>
#include <initguid.h>   // FOLDERID_Pictures defined here, so no -luuid
#include <knownfolders.h>
#include <shlobj.h>

/* MoveFileEx replacing `to`, as POSIX rename does, and on the disk before it returns (a power cut then leaves the old file or
   the new one).  A virus scanner or the search indexer may hold a file that was written a moment ago, often for longer than a
   few frames: tries for about a second, as port/runtime/pcmenu/pm_save.c's fs_move. */
int xsg_w32_rename(const char* from, const char* to) {
    for (int i = 0; i < 25; ++i) {
        if (MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH)) return 0;
        const DWORD e = GetLastError();
        if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION) break;
        Sleep(40);
    }
    return -1;
}

/* The Pictures folder where the user has it (OneDrive or a move in its properties take it out of
   %USERPROFILE%), in the code page fopen uses (UTF-8 under xsg.manifest), '/' between parts.
   %USERPROFILE%/Pictures when the shell does not say or the name does not fit that code page. */
std::string XsgWinPictures() {
    std::string out;
    PWSTR w = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, KF_FLAG_DEFAULT, nullptr, &w)) && w) {
        BOOL lossy = FALSE;
        const UINT cp = GetACP();
        BOOL* ask = cp == CP_UTF8 ? nullptr : &lossy;   // CP_UTF8 takes no lpUsedDefaultChar
        if (const int n = WideCharToMultiByte(cp, 0, w, -1, nullptr, 0, nullptr, ask); n > 1 && !lossy) {
            out.resize(size_t(n));
            WideCharToMultiByte(cp, 0, w, -1, out.data(), n, nullptr, nullptr);
            out.resize(size_t(n - 1));
        }
    }
    CoTaskMemFree(w);
    if (out.empty()) {
        out = XsgWinDir("USERPROFILE");
        if (!out.empty()) out += "/Pictures";
    }
    for (char& c : out)
        if (c == '\\') c = '/';
    return out;
}
