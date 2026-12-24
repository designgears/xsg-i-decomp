/* The system's own file dialogs (SDL3: the common dialog on Windows, the XDG portal on Linux), for the setup
 * screen, the saves and the settings.  One at a time; the answer comes on the main thread, a frame or many later,
 * while the UI goes on drawing.  Paths are UTF-8 with '/' or '\\' as the system gives them. */
#pragma once
#include <functional>
#include <string>
#include <vector>

struct SDL_Window;

namespace pcui {

enum class FileAsk { kOpen, kSave, kFolder };
struct FileKind { std::string name, patterns; };   // {"Disc images (*.iso, *.chd)", "iso;chd"}; "*" is every file
/* path: what was picked, "" when cancelled; error: why no dialog could be shown, else "". */
using FileDone = std::function<void(const std::string& path, const std::string& error)>;

/* start: a folder or a file to begin at, "" or one that is gone: the user's folder.  False: one is open already. */
bool AskFile(FileAsk what, const std::vector<FileKind>& kinds, const std::string& start, FileDone done);
bool FileDialogUp();

/* menu.cpp: the window the dialogs belong to, and once per frame the answers. */
void FileDialogInit(SDL_Window* win);
void FileDialogPoll();

}  // namespace pcui
