/* Letters to choose with a gamepad (osk.h) */
#include "osk.h"

#include "link.h"

#include <algorithm>

namespace pcui {

namespace {

constexpr int kCols = 10, kRows = 5;
constexpr float kKeyH = 52, kGap = 8;
const char* const kLower[4] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm.,'"};
const char* const kUpper[4] = {"!?@#&()_+:", "QWERTYUIOP", "ASDFGHJKL-", "ZXCVBNM.,'"};
/* the last row: what each key does and the columns it takes */
enum Special { kShift, kSpace, kDelete, kDone };
const struct { Special what; int from, cols; } kLast[] = {{kShift, 0, 2}, {kSpace, 2, 4}, {kDelete, 6, 2}, {kDone, 8, 2}};

int g_row, g_col;
bool g_shift;

int LastKey(int col) {
    for (int i = 0; i < 4; ++i)
        if (col < kLast[i].from + kLast[i].cols) return i;
    return 3;
}

void Erase(std::string& text) {
    while (!text.empty()) {
        const bool cont = (static_cast<unsigned char>(text.back()) & 0xc0) == 0x80;
        text.pop_back();
        if (!cont) break;
    }
}

}  // namespace

float OskHeight() { return kRows * kKeyH + (kRows - 1) * kGap; }

void OskOpen(const std::string& text) {
    g_row = 1, g_col = 0;
    g_shift = text.empty();
}

bool Osk(const R& r, std::string& text, int max_bytes) {
    const int was_row = g_row, was_col = g_col;
    if (ui.nav.hit[kUp]) g_row = (g_row + kRows - 1) % kRows;
    if (ui.nav.hit[kDown]) g_row = (g_row + 1) % kRows;
    if (g_row == kRows - 1 && (ui.nav.hit[kLeft] || ui.nav.hit[kRight])) {   // its keys are wider: one press, one key
        const int k = (LastKey(g_col) + (ui.nav.hit[kLeft] ? 3 : 1)) % 4;
        g_col = kLast[k].from;
    } else {
        if (ui.nav.hit[kLeft]) g_col = (g_col + kCols - 1) % kCols;
        if (ui.nav.hit[kRight]) g_col = (g_col + 1) % kCols;
    }
    if (g_row != was_row || g_col != was_col) Sfx(PM_SFX_MOVE);

    const float kw = (r.w - (kCols - 1) * kGap) / kCols;
    auto cell = [&](int row, int col, int cols) {
        return R{r.x + float(col) * (kw + kGap), r.y + float(row) * (kKeyH + kGap), kw * float(cols) + kGap * float(cols - 1), kKeyH};
    };
    auto type = [&](const char* s) {
        if (int(text.size() + std::char_traits<char>::length(s)) > max_bytes) { Sfx(PM_SFX_DENY); return; }
        text += s;
        Sfx(PM_SFX_MOVE);
        g_shift = false;       // a capital for one letter, as on a phone
    };
    int act = -1;              // the key chosen: row * kCols + col
    if (ui.nav.hit[kOk]) act = g_row * kCols + (g_row == kRows - 1 ? kLast[LastKey(g_col)].from : g_col);
    bool done = false;

    const char* const* rows = g_shift ? kUpper : kLower;
    for (int row = 0; row < kRows - 1; ++row)
        for (int col = 0; col < kCols; ++col) {
            const R k = cell(row, col, 1);
            if (Clicked(k)) act = row * kCols + col, g_row = row, g_col = col;
            const Look l = row == g_row && col == g_col ? kFocus : Over(k) ? kHover : kPlain;
            if (l != kFocus) Fill(k, c::kRaised, 7);
            Slab(k, l, 7);
            const char ch[2] = {rows[row][col], 0};
            Text(kRowB, k.cx(), k.cy(), InkOf(l), ch, kC);
        }
    for (const auto& s : kLast) {
        const R k = cell(kRows - 1, s.from, s.cols);
        if (Clicked(k)) act = (kRows - 1) * kCols + s.from, g_row = kRows - 1, g_col = s.from;
        const bool lit = s.what == kShift && g_shift;
        const Look l = g_row == kRows - 1 && LastKey(g_col) == int(&s - kLast) ? kFocus : Over(k) ? kHover : lit ? kCurrent : kPlain;
        if (l != kFocus) Fill(k, c::kRaised, 7);
        Slab(k, l, 7);
        // TR: the on-screen keyboard's own keys: delete the last letter, finished (Shift and Space are key names: English)
        static const char* const kName[] = {"Shift", "Space", N_("Delete"), N_("Done")};
        auto Shown = [&](int w) { return w < 2 ? kName[w] : _(kName[w]); };   // (key names stay English)
        static const Btn kButton[] = {kNext, kAlt2, kAlt, kMenu};   // the button that does it from anywhere
        const float tw = TextW(kRowB, Shown(s.what));
        float pw = Prompt(kButton[s.what], 0, 0, 30, false);
        if (tw + pw + 10 > k.w - 12) pw = 0;    // large text: the word alone
        const float x = k.cx() - (tw + (pw > 0 ? pw + 10 : 0)) * 0.5f;
        if (pw > 0) Prompt(kButton[s.what], x, k.cy(), 30);
        Text(kRowB, x + (pw > 0 ? pw + 10 : 0), k.cy(), InkOf(l), Shown(s.what));
    }

    Special what = kShift;
    bool special = false;
    if (act >= 0 && act / kCols == kRows - 1) special = true, what = kLast[LastKey(act % kCols)].what;
    else if (act >= 0) { const char ch[2] = {rows[act / kCols][act % kCols], 0}; type(ch); }
    if (ui.nav.hit[kAlt]) special = true, what = kDelete;
    if (ui.nav.hit[kAlt2]) special = true, what = kSpace;
    if (ui.nav.hit[kPrev] || ui.nav.hit[kNext]) special = true, what = kShift;
    if (ui.nav.hit[kMenu]) special = true, what = kDone;
    if (special) switch (what) {
        case kShift: g_shift = !g_shift, Sfx(PM_SFX_MOVE); break;
        case kSpace: if (!text.empty()) type(" "); break;
        case kDelete: if (!text.empty()) Erase(text), Sfx(PM_SFX_BACK); break;
        case kDone: done = true; break;
    }
    return done;
}

}  // namespace pcui
