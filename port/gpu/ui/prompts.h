/* Pictures of gamepad and mouse buttons ("Input Prompts" by Kenney, CC0; port/assets/prompts, vendored by
 * port/tools/vendor_prompts.py).  Keys are drawn (../pcui/ui.cpp KeyCap).
 *
 * [display] prompts       auto | xbox | playstation | nintendo | deck | keyboard
 *                         auto: the family of the controller in use ([gamepad] layout; on a Steam
 *                         Deck an Xbox pad is its own controls), the keyboard while that is used.
 * [display] prompt_style  default | white | outline */
#pragma once
#include "imgui.h"

namespace xsgui {

enum PromptButton { kSouth, kEast, kWest, kNorth, kLB, kRB, kLT, kRT, kBack, kStart, kPressL, kPressR, kStickL, kStickR,
                    kPadAll, kPadUp, kPadDown, kPadLeft, kPadRight,                     // the d-pad, and its arms
                    kMouseLeft, kMouseRight, kMouseMiddle, kMouseMove, kMouseWheel, kPromptCount };

/* Once per frame: whether a controller is what is used (for auto). */
void PromptsFrame(bool have_pad);
/* Whether there is a picture of a button in the current family. */
bool PromptIcon(int button);
/* Draw it centred at c with height h (ImGui's pixels; fb: the framebuffer's in one of them), its colours times tint (an
   outline's dark pass: its shape in that colour); false when there is none. */
bool PromptDraw(ImDrawList* dl, int button, ImVec2 c, float h, float alpha, float fb = 1, ImU32 tint = IM_COL32_WHITE);
/* The family in effect: 0 xbox, 1 playstation, 2 nintendo, 3 keyboard, 4 the Steam Deck. */
int PromptFamily();
/* This family instead, until -1: a page that shows the keys beside a pad's buttons. */
void PromptForce(int family);

}  // namespace xsgui
