/*
 * Letters to choose, under a text field (pcui.cpp QuestionDraw) while the gamepad is in use: whoever plays with a pad
 * alone can name a save or a control profile, find a setting, or type a seed.  The d-pad moves, A types, X deletes,
 * Y is a space, LB / RB shift, Menu is done; the mouse can click the keys too.
 */
#pragma once

#include "ui.h"

#include <string>

namespace pcui {

float OskHeight();
/* A field opens: the cursor goes to its first key, capitals for the first letter when it is empty. */
void OskOpen(const std::string& text);
/* Draws it in r and edits text (at most max_bytes); true when Done was chosen. */
bool Osk(const R& r, std::string& text, int max_bytes);

}  // namespace pcui
