/* Damaged PNGs through stb_image as xsg-gpu builds it: texture packs, button pictures, the art book, achievement
   badges from the internet (and their copies in the cache).  stb_image 2.26's JPEG reader overruns its tables on
   damaged files, so only the disc's own pictures (the U.M.N.'s) are given to it.  The good PNGs are drawn here,
   so no file is needed.  fuzz_picture SEED SECONDS */
#include <cstdio>
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"
#include "hurt.h"
#include <ctime>
#include <vector>

static void Put(void* ctx, void* data, int size) {
    auto* v = static_cast<std::vector<unsigned char>*>(ctx);
    v->insert(v->end(), static_cast<unsigned char*>(data), static_cast<unsigned char*>(data) + size);
}

int main(int c, char** v) {
    if (c < 3) return 2;
    srand(unsigned(atoi(v[1])));
    const time_t end = time(nullptr) + atoi(v[2]);
    std::vector<std::vector<unsigned char>> good;
    for (int k = 0; k < 12; k++) {   /* sizes and channels */
        const int w = 1 + rand() % 97, h = 1 + rand() % 61, n = 1 + k % 4;
        std::vector<unsigned char> px(size_t(w) * h * n);
        for (size_t i = 0; i < px.size(); i++) px[i] = (unsigned char)(i * 7 + (i / (w * n)) * 13 + (rand() % 3 ? 0 : rand()));
        std::vector<unsigned char> out;
        stbi_write_png_to_func(Put, &out, w, h, n, px.data(), w * n);
        good.push_back(out);
    }
    unsigned long runs = 0, read = 0;
    while (time(nullptr) < end) {
        const auto& g = good[size_t(rand()) % good.size()];
        std::vector<unsigned char> d(g);
        d.resize(fz_hurt(d.data(), d.size(), d.size(), 64 + size_t(rand()) % 600));
        ++runs;
        int w, h, n;
        if (unsigned char* px = stbi_load_from_memory(d.data(), int(d.size()), &w, &h, &n, 4)) {
            ++read;
            unsigned s = 0;
            for (size_t i = 0; i < size_t(w) * h * 4; i += 61) s += px[i];
            if (s == 1) std::puts("");
            stbi_image_free(px);
        }
    }
    std::printf("pictures: seed %s, %lu damaged, %lu read: no fault\n", v[1], runs, read);
    return 0;
}
