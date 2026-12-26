/* The Controls page's bindings and control profiles (controls.cpp), for page_system.cpp's rows.  A row's target is
   xsg_input.h's mask (a game button, kFight | HUD_DO_*, kAct | an action). */
#ifndef XSG_PCUI_CONTROLS_H
#define XSG_PCUI_CONTROLS_H

#include "ui.h"

#include <cstdint>
#include <string>
#include <vector>

namespace pcui {

/* A binding row's three cells: two keys (or key combinations) and a controller button (or several); more: how many
   others the row has besides. */
struct Cell { bool pad = false, set = false; std::vector<int> codes; };
struct Cells { Cell cell[3]; int more = 0; };
Cells CellsOf(uint32_t target);
/* A cell's keys or buttons, centred on cx; returns the width (draw false: only that). */
float DrawCell(const Cell& c, float cx, float cy, float h, float maxw, ImU32 col, bool draw = true);

/* Asks for a key (cell 0, 1) or a controller button (2) for the row; held together, they make a combination. */
void BindStart(uint32_t target, const char* name, int cell);
void BindClear(uint32_t target, int cell);
void BindMenu(uint32_t target, const char* name);   // the row's own: more bindings, removing one, the mode, the defaults
void BindDraw();            // the question, over the page
void BindCancel();
bool BindPadCancel();     // a wait for a controller button ends (its controller was pulled out): true if one waited
void BindDetail(R& in, uint32_t target);   // the detail panel's lines: every binding, the mode
const char* BindName(uint32_t target);     // the row's name (page_system.cpp)

/* A picture of both sticks and triggers, raw and as the game gets them, for the rows of their settings */
bool StickRow(const std::string& key);
void StickPicture(R& in);

/* The control profiles: named sets of every binding and the controller's and mouse's settings ([gamepad] profile) */
std::string ProfileName();
std::string ProfileShown(const std::string& name = ProfileName());   // as the menus show it
void ProfileMenu();
/* The controller that plays ([gamepad] device) */
std::string DeviceName();
void DeviceMenu();

}  // namespace pcui

#endif
