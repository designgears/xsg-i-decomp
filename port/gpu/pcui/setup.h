/* The first-run setup screen (port/docs/SETUP.md): shown when the game has no usable disc image.  menu.cpp drives
 * it (xsgmenu::SetupBegin / SetupResult) while the game waits for the answer. */
#pragma once
#include <string>

namespace pcui {

/* reason: the XSG_ISO_* code the game found for `tried` ("" none); search_dir: where it looked. */
void SetupOpen(int reason, const std::string& tried, const std::string& search_dir);
void SetupClose();
bool SetupUp();
int SetupAnswer(std::string* path);        // 1 start with *path, -1 quit, 0 not yet
/* A file dropped on the window, or picked: checked at once. */
void SetupTake(const std::string& path, bool initial = false);
/* The buttons, also for the test hook: "choose", "continue", "quit". */
void SetupPress(const char* button);

}  // namespace pcui
