/* Reading the interface aloud, for players who see little or nothing ([audio] read_aloud; port/docs/MENU.md, "Reading aloud").
 *
 * What is said comes from what is drawn: the texts that stand in the focus slab (Slab kFocus, Frame) are the focused thing, in the
 * order they are drawn; a list says where in it the focus is.  The pages add only what is not in the slab: the page or section that
 * opens, why the focused thing cannot be used, its help.  Once a frame (Begin) the line is put together; a line that has stood still
 * for a moment is said when it is not the one said last.  The voice is the system's (aloud.cpp: speech-dispatcher, a screen reader
 * or SAPI, VoiceOver or AVSpeechSynthesizer), on a thread of its own: the newest line cuts off the one before.  With the setting off
 * nothing here does anything, no library is loaded and no thread runs. */
#pragma once
#include <string>
#include <vector>

#include "ui.h"

namespace pcui {

bool AloudOn();                                   // read once a frame (AloudFrame)
/* Once a frame, before anything draws (Begin): what the last frame drew is said, and this frame's collecting starts. */
void AloudFrame(double now);

/* What the drawing tells it (ui.cpp). */
void AloudText(const R& r, const char* s);        // a text drawn there; kept when it lies in a focus
void AloudFocus(const R& r);                      // a focus: the last one of a frame is what is said
void AloudStandIn(const R& r);                    // what stands for a focus where there is none yet ("No items."): read as one
void AloudFrameFocus(const R& r);                 // the same, drawn after what it frames (Frame)
void AloudOff();                                  // the focused thing is drawn as one that cannot be chosen
void AloudList(int sel, int n, const R& area);    // a list with the focus: "3 of 12" when the focus lies in it
void AloudQuiet(bool on);                         // the texts drawn meanwhile are parts of one (Num's digits): not collected
void AloudOver();                                 // what follows lies over all drawn before it (a question): not their lists
std::string AloudJoin(const std::vector<std::string>& v);   // sentences: "Overwrite this save? Its last version ..."
struct AloudHush { AloudHush() { AloudQuiet(true); } ~AloudHush() { AloudQuiet(false); } };

/* What the pages tell it, where the slab does not show it. */
void AloudPage(const std::string& s);             // the page, section or question that opens: said before the focus
void AloudWhy(const std::string& s);              // why the focused thing cannot be used now
void AloudHelp(const std::string& s);             // what it does: said after a short pause, unless the focus moves first
void AloudNow(const std::string& s);              // said at once as it is (a toast, a fight's turn, a line of dialogue)
void AloudHints();                                // the hint bar's buttons and what they do (H, or the left stick's button)
void AloudHud();                                  // fights and the field (aloud_hud.cpp): once a frame, after the HUD has drawn
void AloudToggle();                               // the setting on or off, and that said (Ctrl + Alt + R, anywhere)

/* A text with a button (PM_GLYPH_*) or an arrow in it, in words: the key or the button it is bound to. */
std::string Spoken(const char* s);
std::string PromptWord(int glyph);                // one button's (ui.cpp, as PromptPs2 draws it)

/* The voice (aloud.cpp, aloud_mac.mm). */
bool AloudMute();                                 // it was turned on and no voice answered (the log says why)

}  // namespace pcui
