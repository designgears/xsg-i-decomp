/* The interface's languages, xsg-gpu's side (port/docs/TRANSLATING.md): TS and TNS (xsg_lang.h) for std::string, and the
 * letters of the language in use for the font atlas, which holds only the letters asked for. */
#include "ui.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <vector>

namespace {
std::string Vtrs(const char* ctx, const char* one, const char* many, long n, va_list ap) {
    char b[512];
    va_list again;
    va_copy(again, ap);
    const int len = xsg_vtrf(b, sizeof b, ctx, one, many, n, ap);
    std::string s;
    if (len < int(sizeof b)) {
        s = len > 0 ? std::string(b, size_t(len)) : std::string();
    } else {
        s.resize(size_t(len) + 1);
        xsg_vtrf(s.data(), s.size(), ctx, one, many, n, again);
        s.resize(size_t(len));
    }
    va_end(again);
    return s;
}

/* code points of the language in use past what AddFonts always has (Latin-1), as ImGui ranges */
std::vector<ImWchar> g_ranges{0};
unsigned g_ranges_of;

void Letters(void* ctx, const char* text) {
    auto* set = static_cast<std::vector<ImWchar>*>(ctx);
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p;) {
        unsigned c = *p++;
        const int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
        c &= more == 3 ? 7 : more == 2 ? 15 : more == 1 ? 31 : 127;
        for (int i = 0; i < more && (*p & 0xc0) == 0x80; ++i) c = c << 6 | (*p++ & 63);
        if (c >= 0x100 && c <= 0xffff && !(c >= 0xe000 && c <= 0xf8ff)) set->push_back(ImWchar(c));   // not the buttons' pictures
    }
}
}  // namespace

std::string xsg_trs(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::string s = Vtrs(nullptr, fmt, nullptr, 0, ap);
    va_end(ap);
    return s;
}

std::string xsg_trns(long n, const char* one, const char* many, ...) {
    va_list ap;
    va_start(ap, many);
    std::string s = Vtrs(nullptr, one, many, n, ap);
    va_end(ap);
    return s;
}

namespace pcui {

bool LangFontsChanged() {
    if (g_ranges_of == xsg_lang_gen()) return false;
    g_ranges_of = xsg_lang_gen();
    std::vector<ImWchar> set;
    xsg_lang_each(Letters, &set);
    std::sort(set.begin(), set.end());
    set.erase(std::unique(set.begin(), set.end()), set.end());
    std::vector<ImWchar> r;
    for (size_t i = 0; i < set.size();) {
        size_t j = i;
        while (j + 1 < set.size() && set[j + 1] == set[j] + 1) ++j;
        r.push_back(set[i]), r.push_back(set[j]);
        i = j + 1;
    }
    r.push_back(0);
    if (r == g_ranges) return false;
    g_ranges = std::move(r);
    return true;
}

const ImWchar* LangGlyphs() { return g_ranges.size() > 1 ? g_ranges.data() : nullptr; }

std::string LangMissing() {
    std::string out;
    int n = 0;
    for (size_t i = 0; i + 1 < g_ranges.size(); i += 2)
        for (unsigned c = g_ranges[i]; c <= g_ranges[i + 1]; ++c)
            if (!HasLetter(c) && !(c >= 0x2190 && c <= 0x2193) && n++ < 12) {   // (Text draws the four arrows itself, ui.cpp)
                char b[8];
                int k = 0;
                if (c < 0x800) b[k++] = char(0xc0 | c >> 6);
                else b[k++] = char(0xe0 | c >> 12), b[k++] = char(0x80 | ((c >> 6) & 63));
                b[k++] = char(0x80 | (c & 63));
                out.append(b, size_t(k));
            }
    return out;
}

}  // namespace pcui
