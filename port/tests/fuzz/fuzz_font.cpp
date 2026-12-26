/* Damaged mod fonts (fonts/ *.ttf, *.otf) through what xsg-gpu does with them: page_mods.cpp's check, then Dear ImGui's
   atlas (stb_truetype), merged into the first font as the interface merges it into Barlow.
   fuzz_font SEED SECONDS BASE.ttf FONT.ttf... (BASE is damaged too) */
#include "imgui.h"
#include "hurt.h"
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <vector>

bool xsg_font_usable(const unsigned char* d, size_t n);   /* port/gpu/pcui/font_check.cpp */

int main(int c, char** v) {
    if (c < 4) return 2;
    srand(unsigned(atoi(v[1])));
    const time_t end = time(nullptr) + atoi(v[2]);
    std::vector<std::vector<unsigned char>> good;
    for (int i = 3; i < c; i++) {
        size_t n;
        unsigned char* b = fz_slurp(v[i], &n);
        good.emplace_back(b, b + n);
        free(b);
        if (!xsg_font_usable(good.back().data(), n)) { std::fprintf(stderr, "%s: a good font is refused\n", v[i]); return 1; }
    }
    static const ImWchar kMore[] = {0x0020, 0x00FF, 0x0100, 0x024F, 0x0370, 0x03FF, 0x0400, 0x052F, 0x1E00, 0x1EFF, 0x2000, 0x206F, 0x20A0, 0x20CF, 0};
    unsigned long runs = 0, taken = 0;
    while (time(nullptr) < end) {
        const auto& g = good[size_t(rand()) % good.size()];
        std::vector<unsigned char> d(g);
        d.resize(fz_hurt(d.data(), d.size(), d.size(), 2048 + size_t(rand()) % (d.size() / 2)));
        ++runs;
        if (!xsg_font_usable(d.data(), d.size())) continue;
        ++taken;
        if (const char* keep = getenv("FZ_KEEP")) {   /* the input being tried, to look at after a fault */
            FILE* k = fopen(keep, "wb");
            if (k) fwrite(d.data(), 1, d.size(), k), fclose(k);
        }
        ImFontAtlas atlas;
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        cfg.OversampleH = cfg.OversampleV = 1;
        const float size = 16.0f + float(rand() % 60);
        atlas.AddFontFromMemoryTTF(good[0].data(), int(good[0].size()), size, &cfg);
        cfg.MergeMode = true;
        atlas.AddFontFromMemoryTTF(d.data(), int(d.size()), size, &cfg, kMore);
        unsigned char* px;
        int w, h;
        atlas.GetTexDataAsAlpha8(&px, &w, &h);
    }
    std::printf("fonts: seed %s, %lu damaged, %lu taken: no fault\n", v[1], runs, taken);
    return 0;
}
