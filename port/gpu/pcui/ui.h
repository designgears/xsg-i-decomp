/* The native PC UI: drawing, type, input and motion shared by its pages (port/gpu/pcui/).
 *
 * Coordinates are units: the window is always 1080 units high, whatever its size, and `ui.W` units
 * wide (1440 at 4:3, 1920 at 16:9, 2580 on a 3440 x 1440 ultrawide).  Pages lay out in ui.page, the
 * content column (at most 1800 wide, centred).
 *
 * The look: the game's picture, blurred and dimmed; flat ink panels with one cut corner; one focus
 * language, a solid gold slab with dark text, for rows, tabs, buttons and slots alike.  HP is green,
 * EP blue, a boost pink, a gain green, a loss red.  Navigation never waits for motion: the focus is where
 * the press put it in the same frame, and what it left behind fades (Slab); lists come in row by row, bars
 * and scrolling ease.  All of it stands still with [display] ui_motion off.
 */
#pragma once
#include <cstdint>
#include <string>

#include "imgui.h"
#include "xsg_lang.h"

namespace pcui {

/* ------------------------------------------------------------- colours */
namespace c {
constexpr ImU32 kInk = IM_COL32(7, 11, 19, 255);           // text on gold; the darkest fill
constexpr ImU32 kPanel = IM_COL32(12, 18, 31, 214);
constexpr ImU32 kRaised = IM_COL32(27, 38, 60, 226);       // a card on a panel
constexpr ImU32 kWell = IM_COL32(4, 7, 13, 150);           // a recess: bar tracks, empty slots
constexpr ImU32 kLine = IM_COL32(255, 255, 255, 24);
constexpr ImU32 kText = IM_COL32(236, 240, 247, 255);
constexpr ImU32 kText2 = IM_COL32(166, 180, 204, 255);
constexpr ImU32 kText3 = IM_COL32(112, 127, 155, 255);
constexpr ImU32 kGold = IM_COL32(243, 188, 74, 255);
constexpr ImU32 kGoldDeep = IM_COL32(122, 88, 24, 255);
constexpr ImU32 kHp = IM_COL32(92, 211, 156, 255);
constexpr ImU32 kEp = IM_COL32(98, 166, 255, 255);
constexpr ImU32 kUp = IM_COL32(118, 222, 150, 255);
constexpr ImU32 kDown = IM_COL32(255, 122, 104, 255);
constexpr ImU32 kWarn = IM_COL32(255, 122, 104, 255);
constexpr ImU32 kBoost = IM_COL32(255, 104, 164, 255);     // the battle's: boosts, criticals, points
constexpr ImU32 kCrit = IM_COL32(255, 158, 66, 255);
constexpr ImU32 kPoints = IM_COL32(104, 214, 255, 255);
constexpr ImU32 kBio = IM_COL32(244, 104, 92, 255);        // what the enemies are, as the game colours it
constexpr ImU32 kMech = IM_COL32(88, 206, 132, 255);
constexpr ImU32 kGnosis = IM_COL32(244, 190, 72, 255);
}  // namespace c
inline ImU32 Fade(ImU32 col, float a) {
    const float v = float((col >> 24) & 0xff) * (a < 0 ? 0 : a > 1 ? 1 : a);
    return (col & 0x00ffffffu) | (ImU32(v + 0.5f) << 24);
}
ImU32 Mix(ImU32 a, ImU32 b, float t);

/* ------------------------------------------------------------- geometry */
struct R {
    float x = 0, y = 0, w = 0, h = 0;
    float r() const { return x + w; }
    float b() const { return y + h; }
    float cx() const { return x + w * 0.5f; }
    float cy() const { return y + h * 0.5f; }
    R in(float d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
    R in(float dx, float dy) const { return {x + dx, y + dy, w - 2 * dx, h - 2 * dy}; }
    bool has(ImVec2 p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
    /* Cut a strip off a side; `gap` is lost between them. */
    R top(float n, float gap = 0) { R t{x, y, w, n}; y += n + gap; h -= n + gap; return t; }
    R bottom(float n, float gap = 0) { R t{x, y + h - n, w, n}; h -= n + gap; return t; }
    R left(float n, float gap = 0) { R t{x, y, n, h}; x += n + gap; w -= n + gap; return t; }
    R right(float n, float gap = 0) { R t{x + w - n, y, n, h}; w -= n + gap; return t; }
};

/* ------------------------------------------------------------- input */
enum Device { kKeyboard = 0, kPad = 1, kMouse = 2 };
/* The abstract buttons: pad names, and the keyboard's keys (ui.cpp kKeys). */
enum Btn { kOk = 0, kBack, kAlt, kAlt2, kPrev, kNext, kPrevSub, kNextSub, kUp, kDown, kLeft, kRight, kMenu, kBtns };
struct Nav {
    bool hit[kBtns] = {};      // pressed this frame (the directions repeat while held)
    ImVec2 mouse{-1, -1};      // units
    bool click = false, held = false;
    float wheel = 0;
    std::string text;          // typed this frame (UTF-8), for a text field
    bool backspace = false;
    bool any() const { for (bool h : hit) if (h) return true; return click || wheel != 0; }
};

/* ------------------------------------------------------------- the frame */
struct Ui {
    ImDrawList* dl = nullptr;
    float s = 1;               // pixels per unit
    float W = 1920, H = 1080;
    float side = 40;           // how far from the left and right edges the HUD's parts stand ([display] hud_inset)
    float scene = 0;           // where the scene drawn wide begins: past widescreen's limit there is black beside it
    R page;                    // the content column
    double t = 0;              // seconds
    float dt = 1 / 60.0f;
    float a = 1;               // everything drawn is faded by this (opening, page changes)
    Nav nav;
    Device device = kKeyboard; // what was used last: prompts follow it
    bool block = false;        // a modal is over the page: the page gets no input
    bool motion = true;        // [display] ui_motion
};
extern Ui ui;
inline bool Hit(Btn b) { return !ui.block && ui.nav.hit[b]; }
/* The mouse on a rectangle: Over (hovering: lights it up, nothing more), Clicked (pressed on it).
   Of several things that show something when chosen, a click chooses one, and a click on the one chosen is OK.
   A button, a tab, a setting's control or an answer to a question does its work at the first click. */
bool Over(const R& r);
bool Clicked(const R& r);
/* The press (or click) has done its work: nothing drawn later in this frame gets it.  Wherever OK moves the
   focus into something that takes OK itself (a list, a question), or one press would do both. */
void Eat();
/* The game's menu sounds, sent to the game (link.h). */
void Sfx(int pm_sfx);

/* ------------------------------------------------------------- type */
enum Type {
    kMicro = 0,    // 19, condensed: units, tags
    kLabel,        // 23, condensed: field labels
    kBody,         // 24: sentences
    kRow,          // 27: list rows
    kRowB,         // 27 semibold: names
    kNum,          // 29, condensed semibold: figures
    kHead,         // 37, condensed semibold: section heads
    kTitle,        // 60, condensed semibold: the page's name, a character's name
    kTalk,         // 38: what people say, subtitles
    kTypes
};
enum Align { kL = 0, kC = 1, kRt = 2 };
/* One line, its capitals centred on `mid`.  maxw: a longer line is cut with an ellipsis.  Returns its width.
   Texts may hold the PM_GLYPH_* buttons (pm.h): drawn as the prompt of the device in use. */
float Text(Type t, float x, float mid, ImU32 col, const char* s, Align al = kL, float maxw = 0);
float TextW(Type t, const char* s);
/* The same at k times its size, for text on the scene. */
float TextAt(Type t, float k, float x, float mid, ImU32 col, const char* s, Align al = kL);
/* [display] text_size, 0.8 .. 1.5: what is there to be read (what people say, subtitles, a shop's wares, mail, choices). */
float ReadK();
/* The least size t is drawn at, times its own: a smaller one is raised to it (a small screen); what grows with its words */
float Least(Type t);
/* Two lines laid one over the other a step apart at their own sizes (a name over what it is): the step at the sizes they
   are drawn at now */
float Step(Type a, Type b, float step);
/* While one lives, all text (Text, TextW, Para, LineH) is k times its size: a size of its own, [display] text_size is in it
   or not for it.  k = 0: the menus' own size again (TextRoom), inside another. */
struct TextScale {
    explicit TextScale(float k);
    ~TextScale();
    TextScale(const TextScale&) = delete;
    TextScale& operator=(const TextScale&) = delete;
    float keep;
    bool sized;
    int fit_t;
    float fit_k;
};
/* The menus' type follows [display] text_size (the more of it the smaller a face is), and a line that has a width to keep
   to (Text's maxw) is only as large as fits in it.  While one lives, text_size counts only up to `most`: a page that has
   no room for more. */
struct TextRoom {
    explicit TextRoom(float most);
    ~TextRoom();
    TextRoom(const TextRoom&) = delete;
    TextRoom& operator=(const TextRoom&) = delete;
    float keep;
};
/* Wrapped text from the top `y`; returns its height.  draw = false only measures; center: each line centered in `w`. */
float Para(Type t, float x, float y, float w, ImU32 col, const char* s, int max_lines = 99, bool draw = true, bool center = false);
float LineH(Type t);
/* A description of the game's: its first line ("One enemy/Near/Slash/Fire") as tags, the rest as Para does it. */
float Describe(Type t, float x, float y, float w, ImU32 col, const char* s, int max_lines = 99, bool draw = true);
/* A figure with tabular digits, right-aligned at x: columns stay put while they count. */
void Num(Type t, float right, float mid, ImU32 col, int v, const char* suffix = nullptr);
std::string Group(int64_t v);   // 1,234,567
enum IconSize { kIcoS = 0, kIcoM, kIcoL, kIcoSizes };   // 26, 38, 72
void Icon(IconSize sz, const char* icon, float cx, float cy, ImU32 col);
void IconAt(const char* icon, float cx, float cy, float size, ImU32 col);   // any size, from the nearest of those

/* ------------------------------------------------------------- shapes */
void Fill(const R& r, ImU32 col, float cut = 0);            // cut: the bottom right corner's, units
void Stroke(const R& r, ImU32 col, float th = 1.5f, float cut = 0);
void GradH(const R& r, ImU32 l, ImU32 rt);
void GradV(const R& r, ImU32 t, ImU32 b);
void Line(float x0, float y0, float x1, float y1, ImU32 col, float th = 1.5f);
void Disc(float cx, float cy, float rad, ImU32 col);
void Ring(float cx, float cy, float rad, ImU32 col, float th);
void Tri(ImVec2 a, ImVec2 b, ImVec2 cc, ImU32 col);
/* A picture; uv in 0..1.  Bottom right corner cut as Fill's. */
void Image(uint64_t tex, const R& r, ImVec2 uv0 = {0, 0}, ImVec2 uv1 = {1, 1}, ImU32 tint = IM_COL32_WHITE, float cut = 0);
/* The whole picture, coming in from nothing over the first `fade` (0..1) of its width. */
void ImageFade(uint64_t tex, const R& r, float fade, ImU32 tint = IM_COL32_WHITE);
/* A convex shape, up to 8 points (units), and a picture cut to one: `pic` is where the whole picture would be. */
void Poly(const ImVec2* pts, int n, ImU32 col);
void ImagePoly(uint64_t tex, const ImVec2* pts, int n, const R& pic, ImU32 tint = IM_COL32_WHITE);
void PushClip(const R& r);
void PopClip();
/* A panel: the ink, a light edge along its top, its cut corner. */
void Panel(const R& r);
/* The hairline a panel's top and cut corner have, for grounds drawn by hand. */
void Edge(const R& r, float cut);
/* A soft light: `col` in its middle, nothing at its rim. */
void Glow(float cx, float cy, float rx, float ry, ImU32 col);
/* What moves behind the menus: two lights that drift, dust in them.  Without motion they stand still. */
void Ambient();
/* Rounded, for keys and small tags; only these are. */
void Round(const R& r, ImU32 col, float rad);
/* The focus slab, or the quiet look of what is current while the focus is elsewhere. */
enum Look { kPlain = 0, kFocus, kCurrent, kHover, kOff };
void Slab(const R& r, Look l, float cut = 9);
/* The gold frame around the chosen one of some cards: it slides from one to the next.  Drawn after all of them. */
void Frame(const char* group, const R& r, float cut = 12);
/* A row's text colour under a look (main, and the second one). */
ImU32 InkOf(Look l, bool enabled = true);
ImU32 Ink2Of(Look l, bool enabled = true);

/* ------------------------------------------------------------- motion */
/* `v` follows `target` (exponential); a new key starts at the target.  key: any stable number. */
float Ease(uint64_t key, float target, float rate = 16.0f);
/* The share of the way a value that follows its target (a list's scroll, a map's view) goes this frame: the same at any
   frame rate, and all of it with `ui_motion` off, which nothing that follows may ignore. */
float Follow(float rate);
uint64_t Key(const char* name, int i = 0, int j = 0);
float Smooth(float t);   // 0..1 -> ease in-out
float Out(float t);      // 0..1 -> fast, then settling
/* Seconds since a key was first asked for (forgotten once nobody asks for a quarter of a second), and how far something
   that comes in over `dur` seconds after `delay` has got, 0..1; without motion it is there. */
double Since(uint64_t key);
float In(uint64_t key, float dur, float delay = 0);
void Again(uint64_t key);   // it comes in once more
void Resumed();             // xsg-gpu was started again (lost.cpp): what is asked for in its first second is there at once

/* ------------------------------------------------------------- widgets */
/* A bar: value/max, eased; ghost: where it would be after an action (drawn lighter, or as a red loss). */
void Bar(const R& r, uint64_t key, float v, float max, ImU32 col, float ghost = -1);
/* A pressable button; returns true when activated (OK on focus, or a click). */
bool Button(const R& r, const char* label, bool focus, bool enabled = true, const char* icon = nullptr);
/* A prompt (the device's button) centred at (cx, cy); returns its width. */
float Prompt(int btn, float x, float cy, float h, bool draw = true);
/* A PS2 button named by a text (PM_GLYPH_*): the button or key it is bound to; the pictures of the battle's texts. */
float PromptPs2(int glyph, float x, float cy, float h, ImU32 col, bool draw = true);
/* A key, h high.  col: the text's colour beside it; gold: it is being pressed. */
float KeyCap(const char* label, float x, float cy, float h, ImU32 col, bool draw = true);
float CapH(float h);                    // as high as KeyCap draws one of `h`: more in a small window
inline float PillH() { return std::max(34.0f, CapH(25) + 8); }      // the dark pill round a key and its word
/* A picture of prompts.h (xsgui::PromptButton); 0: there is none.  col: the text's colour beside it; a dark one (an
   outline's pass, Lit) draws the picture's shape in it, so the picture keeps its holes. */
float PadButton(int button, float x, float cy, float h, bool draw = true, ImU32 col = 0);
/* The hints at the foot of the screen, collected during the frame; each is clickable. */
void Hint(int btn, const char* label);
void HintsDraw(const R& bar);   // the labels are cut to fit bar.w
float HintsW();                 // their whole width
void PressNext(Btn b);         // as if pressed, for the next frame (pcui.cpp)
/* A short message over the page's foot ("Shion already knows this Ether."); bad: with the refusal sound. */
void Toast(const char* msg, bool bad, bool sound = true);
void ToastDraw();
bool ToastUp(double t);
void ToastClear();

/* A scrolling list.  The caller keeps the state; draw(i, row, look) draws one row. */
struct List {
    int sel = 0;
    float scroll = 0;          // units
    float target = 0;
    bool dragging = false;     // the scroll bar's slider is held,
    float grip = 0;            // this far below its top
    bool clicked = false;      // this frame a click chose a row (it did not activate it): the list should have the focus
    double born = -10, seen = -10;   // the rows come in one after the other
};
template <class F>
int ListRun(List& l, const R& area, float row_h, int n, bool focus, F draw);   // the activated row, or -1
/* While a list's rows draw, a line too long for its room keeps the list's size and ends in an ellipsis: drawn smaller to
   fit (Text's maxw, over 100 % text_size), one title stood smaller than its neighbors. */
struct ListText { bool keep; ListText(); ~ListText(); };
/* Its parts (ui.cpp); ListRun is the loop over them. */
int ListInput(List& l, const R& area, float row_h, int n, bool focus);
void ListScrollbar(List& l, const R& area, float row_h, int n);
/* Row i of those that show, coming in: moves it, returns its opacity.  ListFrame once per frame before them. */
void ListFrame(List& l);
float ListIn(const List& l, int i, R* r);

template <class F>
int ListRun(List& l, const R& area, float row_h, int n, bool focus, F draw) {
    const int act = ListInput(l, area, row_h, n, focus);
    PushClip({area.x - 2, area.y - 1, area.w + 4, area.h + 2});
    ListFrame(l);
    const int first = l.scroll > 0 ? int(l.scroll / row_h) : 0;
    const float keep = ui.a, w = float(n) * row_h > area.h + 1 ? area.w - 16 : area.w;     // beside the scroll bar
    const ListText same;
    for (int i = first; i < n; ++i) {
        R r{area.x, area.y + float(i) * row_h - l.scroll, w, row_h};
        if (r.y >= area.b()) break;
        const Look look = i == l.sel ? (focus ? kFocus : kCurrent) : (!l.dragging && Over(r) && area.has(ui.nav.mouse) ? kHover : kPlain);
        ui.a = keep * ListIn(l, i - first, &r);
        draw(i, r, look);
        ui.a = keep;
    }
    PopClip();
    ListScrollbar(l, area, row_h, n);
    return act;
}

/* A row of tabs; returns true when `cur` changed (a click; the shoulder buttons are the page's). */
bool Tabs(const R& r, const char* const* names, int n, int* cur, Type t = kLabel, float pad = 20, const uint32_t dim = 0);
float TabsEnd();   // where the last Tabs row ended: its next-tab button goes after it

/* ------------------------------------------------------------- languages (lang_ui.cpp, xsg_lang.h) */
bool LangFontsChanged();        // the language in use needs other letters: the atlas is made again
const ImWchar* LangGlyphs();    // those letters past Latin-1 as ImGui's ranges, null: none
std::string LangMissing();      // some of them that no font in use has
bool HasLetter(unsigned c);     // the menus' type has it

/* ------------------------------------------------------------- set-up */
void AddFonts(ImFontAtlas* atlas, float px_per_unit, const ImFontConfig& cfg);   // menu.cpp FontsUp
/* The fonts/ of the mods in use (page_mods.cpp): merged into a face for the letters it lacks; and whether they changed
   since the atlas was made (then it is made again). */
void AddModFonts(ImFontAtlas* atlas, float size, const ImFontConfig& cfg);
bool ModFontsChanged();
/* Once per frame, before anything draws: the window in ImGui's pixels. */
void Begin(ImDrawList* dl, float w, float h, float fb, double t, const Nav& nav, Device dev);   // fb: framebuffer pixels per ImGui pixel
void End();   // after everything: forgets motion that nobody asked for this frame

}  // namespace pcui
