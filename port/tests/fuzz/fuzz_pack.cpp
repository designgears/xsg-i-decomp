/* Texture packs' files (engine/eg_surface_pack.cpp PackRead, MODS_TEXTURES.md): damaged PNG and DDS files of every kind
   the renderer reads (RGBA8, BGRA8, BC1, BC2, BC3, BC7 with and without the DX10 header), read as a pack's file is, with
   the card reading BC or not and any budget.  The good files are made here, so no file is needed.
     fuzz_pack SEED SECONDS DIR      DIR: a folder for the one file being read */
#include "../../gpu/engine/eg_surface_pack.cpp"

#include <ctime>

#include "hurt.h"

/* What the reader asks of the rest of the renderer and of the mods: nothing that matters here */
extern "C" {
FILE* xsg_mods_fopen(const char* path, const char* mode) { return std::fopen(path, mode); }
void xsg_mods_each(unsigned, void (*)(void*, const char*, const char*), void*) {}
unsigned xsg_mods_gen(void) { return 0; }
int xsg_mods_data_dir(char*, size_t) { return 0; }
int xsg_mods_active(void) { return 0; }
int xsg_mods_cache_dir(char*, size_t) { return 0; }
void xsg_mods_list(const char*, void (*)(void*, const char*, int), void*) {}
}
namespace eg::surface {
std::vector<uint32_t> Upscale(const std::vector<uint32_t>&, int, int) { return {}; }
void Enter() {}
void Leave() {}
}

namespace {

void Put32(std::vector<uint8_t>& d, size_t at, uint32_t v) { std::memcpy(&d[at], &v, 4); }

/* A DDS file of w x h with all its mipmaps: four = "DXT1".. or 0 for 32-bit texels (bgra: red in the third byte), dxgi > 0 the DX10 header */
std::vector<uint8_t> Dds(uint32_t w, uint32_t h, const char* four, uint32_t dxgi, bool bgra) {
    std::vector<uint8_t> d(dxgi ? 148 : 128);
    std::memcpy(d.data(), "DDS ", 4);
    Put32(d, 4, 124), Put32(d, 12, h), Put32(d, 16, w);
    const int block = !four && (!dxgi || dxgi == 28 || dxgi == 87) ? 0 : (four && !std::strcmp(four, "DXT1")) || dxgi == 71 ? 8 : 16;
    uint32_t levels = 0;
    for (uint32_t x = w, y = h;; x = std::max(1u, x / 2), y = std::max(1u, y / 2)) {
        ++levels;
        const size_t n = block ? size_t((x + 3) / 4) * ((y + 3) / 4) * block : size_t(x) * y * 4;
        for (size_t i = 0; i < n; ++i) d.push_back(uint8_t(rand()));
        if (x == 1 && y == 1) break;
    }
    Put32(d, 28, levels);
    if (dxgi) Put32(d, 80, 4), std::memcpy(&d[84], "DX10", 4), Put32(d, 128, dxgi);
    else if (four) Put32(d, 80, 4), std::memcpy(&d[84], four, 4);
    else Put32(d, 80, 0x41), Put32(d, 88, 32), Put32(d, 92, bgra ? 0xff0000 : 0xff);
    return d;
}

void Add(void* ctx, void* data, int size) {
    auto* v = static_cast<std::vector<uint8_t>*>(ctx);
    v->insert(v->end(), static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
}

}  // namespace

int main(int argc, char** argv) {
    using eg::surface::PackRead;
    using eg::surface::Read;
    if (argc != 4) return std::fprintf(stderr, "usage: fuzz_pack SEED SECONDS DIR\n"), 2;
    const unsigned seed = unsigned(std::strtoul(argv[1], nullptr, 10));
    std::srand(seed);
    const time_t end = std::time(nullptr) + std::atoi(argv[2]);
    const std::string path = std::string(argv[3]) + "/0123456789abcdef-pack.bin";
    struct Good { std::vector<uint8_t> d; int w, h; };
    std::vector<Good> good;
    const char* fours[] = {"DXT1", "DXT3", "DXT5"};
    const uint32_t dxgis[] = {71, 74, 77, 98, 28, 87};
    for (int k = 0; k < 18; ++k) {
        const int w = 4 << (rand() % 5), h = 4 << (rand() % 5);
        if (k < 3) good.push_back({Dds(w, h, fours[k], 0, false), w, h});
        else if (k < 9) good.push_back({Dds(w, h, nullptr, dxgis[k - 3], false), w, h});
        else if (k < 11) good.push_back({Dds(w, h, nullptr, 0, k == 10), w, h});
        else {                                  /* PNGs of 1 to 4 channels */
            const int n = 1 + k % 4;
            std::vector<uint8_t> px(size_t(w) * h * n), png;
            for (auto& b : px) b = uint8_t(rand());
            stbi_write_png_to_func(Add, &png, w, h, n, px.data(), w * n);
            good.push_back({png, w, h});
        }
    }
    for (const Good& g : good) {                /* each good file is read whole */
        if (FILE* f = std::fopen(path.c_str(), "wb")) std::fwrite(g.d.data(), 1, g.d.size(), f), std::fclose(f);
        if (PackRead(path, g.w, g.h, true, true, 64, size_t(1) << 30).levels.empty())
            return std::printf("packs: a good file of %d x %d is refused\n", g.w, g.h), 1;
    }
    std::FILE* quiet = std::freopen("/dev/null", "w", stderr);   /* (every damaged file is logged) */
    (void)quiet;
    unsigned long files = 0, read = 0;
    std::vector<uint8_t> d;
    while (std::time(nullptr) < end) {
        const Good& g = good[size_t(rand()) % good.size()];
        d = g.d;
        d.resize(d.size() + 4096);
        d.resize(fz_hurt(d.data(), g.d.size(), d.size(), 160));
        if (FILE* f = std::fopen(path.c_str(), "wb")) std::fwrite(d.data(), 1, d.size(), f), std::fclose(f);
        const Read r = PackRead(path, rand() % 3 ? g.w : 1 + rand() % 64, rand() % 3 ? g.h : 1 + rand() % 64, rand() % 2, rand() % 2, rand() % 256,
                                rand() % 2 ? size_t(1) << 30 : size_t(rand()) % 70000);
        for (const auto& l : r.levels)
            for (size_t i = 0; i < l.size(); i += 97) (void)*(volatile const uint8_t*)&l[i];
        ++files, read += !r.levels.empty();
    }
    std::remove(path.c_str());
    std::printf("packs: seed %u, %lu damaged, %lu read: no fault\n", seed, files, read);
    return 0;
}
