/*
 * Textures from files (port/docs/MODS_TEXTURES.md): what the mods in use have in their folders textures/, and the game's own textures written
 * out for people who paint.  A file is found by the key its name begins with: the hash of the texture's texels (eg_surface.cpp Key), the
 * same in every room and every file of the disc that has that picture.  The mods themselves are port/runtime/xsg_mods.h's; Scan is all this
 * file asks of them.
 */
#include "eg_surface.h"

#ifdef _WIN32
#include <windows.h>
#endif
#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "../../runtime/xsg_mods.h"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"
#pragma GCC diagnostic pop

namespace eg::surface {
namespace {

void Log(const char* f, ...) __attribute__((format(printf, 1, 2)));
void Log(const char* f, ...) {
    char b[1200];
    va_list a;
    va_start(a, f);
    std::vsnprintf(b, sizeof b, f, a);
    va_end(a);
    std::fprintf(stderr, "[surface] %s\n", b);
}

std::mutex& g_lock = *new std::mutex;           /* (the thread may still wait on them when the program ends) */
std::condition_variable& g_wake = *new std::condition_variable;
struct Entry { File file; bool used = false; Surface surface; };
std::atomic<bool> g_surfaces;
/* a texture's key and which of its files: kPicture, kNormals, kMetalRough, kSurface */
struct Slot {
    uint64_t key;
    int map;
    bool operator==(const Slot& o) const { return key == o.key && map == o.map; }
};
struct SlotHash { size_t operator()(const Slot& s) const { return size_t(s.key ^ uint64_t(s.map) * 0x9e3779b97f4a7c15ull); } };
using Files = std::unordered_map<Slot, Entry, SlotHash>;
Files& g_files = *new Files;
std::atomic<uint32_t> g_gen{1};

struct Out { uint64_t key; std::string name; std::vector<uint32_t> px; int w, h; bool alpha, over; };
std::deque<Out>& g_out = *new std::deque<Out>;

/* "3f0c19a2b4d5e6f7.png", "char/3f0c19a2b4d5e6f7-shion_eye2.dds": sixteen hex digits, then anything.  map: what the name ends in before
   its extension, ".normal" (kNormals), ".metalrough" (kMetalRough) or ".surface" (kSurface), else kPicture */
bool KeyOf(const char* rel, uint64_t* key, int* map = nullptr) {
    const char* base = rel;
    for (const char* c = rel; *c; ++c)
        if (*c == '/' || *c == '\\') base = c + 1;
    uint64_t k = 0;
    for (int i = 0; i < 16; ++i) {
        const char c = base[i];
        const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0) return false;
        k = k << 4 | uint64_t(v);
    }
    const char end = base[16];
    if (end && end != '.' && end != '-' && end != '_' && end != ' ') return false;
    *key = k;
    if (map) {
        *map = kPicture;
        const char* dot = std::strrchr(base, '.');
        const size_t stem = dot ? size_t(dot - base) : std::strlen(base);
        auto ends = [&](const char* e) {
            const size_t n = std::strlen(e);
            if (stem < 16 + n) return false;
            for (size_t i = 0; i < n; ++i)
                if ((base[stem - n + i] | 0x20) != e[i]) return false;     /* (e: lower case and dots) */
            return true;
        };
        if (ends(".normal")) *map = kNormals;
        else if (ends(".metalrough")) *map = kMetalRough;
        else if (ends(".surface")) *map = kSurface;
    }
    return true;
}

#ifdef _WIN32
std::wstring Wide(const std::string& s) {
    std::wstring w(s.size() + 1, L'\0');
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), int(w.size()));
    w.resize(n > 0 ? size_t(n - 1) : 0);
    return w;
}
#endif

uint64_t Stamp(const std::string& path) {       /* 0: not there */
#ifdef _WIN32
    struct _stat64 st;
    if (_wstat64(Wide(path).c_str(), &st)) return 0;
    return (uint64_t(st.st_mtime) * 1000003u ^ uint64_t(st.st_size) << 1) | 1;
#else
    struct stat st;
    if (stat(path.c_str(), &st)) return 0;
#ifdef __APPLE__
    const struct timespec& t = st.st_mtimespec;
#else
    const struct timespec& t = st.st_mtim;
#endif
    return ((uint64_t(t.tv_sec) * 1000000007u + uint64_t(t.tv_nsec)) * 1000003u ^ uint64_t(st.st_size) << 1) | 1;
#endif
}

void MakeDir(const std::string& path) {
#ifdef _WIN32
    CreateDirectoryW(Wide(path).c_str(), nullptr);
#else
    mkdir(path.c_str(), 0755);
#endif
}

/* Where the game puts the pictures of mods' .glb it made, at their own size (port/runtime/mods_models.c), and their names
 * (hash: changes as the game writes them; Stamp of the folder may not, within a second, on Windows) */
std::string MadeDir() {
    char d[1024];
    return xsg_mods_active() && xsg_mods_cache_dir(d, sizeof d) ? std::string(d) + "/textures" : std::string();
}

void MadeList(const std::string& dir, std::vector<std::pair<std::string, std::string>>* list, uint64_t* hash) {
    struct Ctx { const std::string& dir; std::vector<std::pair<std::string, std::string>>* list; uint64_t h; } c{dir, list, 1};
    if (!dir.empty())
        xsg_mods_list(dir.c_str(), [](void* ctx, const char* name, int is_dir) {
            auto* c = static_cast<Ctx*>(ctx);
            const size_t n = std::strlen(name);
            if (is_dir || n < 21 || (std::strcmp(name + n - 4, ".png") && std::strcmp(name + n - 4, ".txt"))) return;
            for (const char* p = name; *p; ++p) c->h = (c->h ^ uint8_t(*p)) * 0x100000001b3ull;
            c->h = (c->h ^ '/') * 0x100000001b3ull;
            if (c->list) c->list->emplace_back(name, c->dir + "/" + name);
        }, &c);
    if (hash) *hash = c.h;
}

/* KEY.surface.txt: a word and its values a line; what is not known is passed over */
Surface ReadSurface(const std::string& path) {
    Surface s;
    std::FILE* f = xsg_mods_fopen(path.c_str(), "rb");
    if (!f) return s;
    char line[160], word[32];
    for (int n = 0; n < 64 && std::fgets(line, sizeof line, f); ++n) {
        float v[4] = {};
        int on;
        if (std::sscanf(line, "kind %31s", word) == 1) {
            const char* const names[] = {"plain", "hair", "skin", "cloth", "eye"};
            for (int k = 0; k < 5; ++k)
                if (!std::strcmp(word, names[k])) s.kind = Kind(k);
        } else if (std::sscanf(line, "occlusion %d", &on) == 1) {
            s.occlusion = on != 0;
        } else if (std::sscanf(line, "roughness %f", v) == 1) {
            s.roughness = std::clamp(v[0], 0.0f, 1.0f);
        } else if (std::sscanf(line, "sheen %f %f %f %f", v, v + 1, v + 2, v + 3) == 4) {
            for (int k = 0; k < 4; ++k) s.sheen[k] = std::clamp(v[k], 0.0f, 1.0f);
        }
    }
    std::fclose(f);
    return s;
}

/* The one join with the mods: the files of their folders textures/, the first mod's where two have one; then what the game made */
void Scan(Files* files) {
    std::vector<std::pair<std::string, std::string>> list;      /* (xsg_mods_each holds a lock while it calls back: only collected there) */
    xsg_mods_each(XSG_MOD_TEXTURES, [](void* ctx, const char* rel, const char* path) {
        static_cast<std::vector<std::pair<std::string, std::string>>*>(ctx)->emplace_back(rel, path);
    }, &list);
    MadeList(MadeDir(), &list, nullptr);
    int unknown = 0;
    bool surfaces = false;
    for (const auto& [rel, path] : list) {
        uint64_t key;
        int map;
        if (!KeyOf(rel.c_str(), &key, &map)) {
            if (rel.size() > 4 && rel.compare(rel.size() - 4, 4, ".txt") && rel.compare(rel.size() - 4, 4, ".ini") && ++unknown <= 5) Log("%s: its name does not begin with a texture's key", path.c_str());
            continue;
        }
        files->emplace(Slot{key, map}, Entry{{path, Stamp(path)}, false, map == kSurface ? ReadSurface(path) : Surface()});
        surfaces |= map == kSurface;
    }
    g_surfaces = surfaces;
    if (!list.empty()) Log("%zu textures from files, %d names not understood", files->size(), unknown);
}

/* ---- Written out --------------------------------------------------------------------------------------------------- */

std::string g_out_dir;
std::unordered_set<uint64_t> g_written;
std::unordered_set<std::string> g_named;       /* "key name" in index.txt */

void Write(Out& o) {
    if (g_out_dir.empty()) {
        char d[1024];
        if (!xsg_mods_data_dir(d, sizeof d)) return;
        g_out_dir = std::string(d) + "/textures_written";
        MakeDir(d), MakeDir(g_out_dir);
        if (std::FILE* f = xsg_mods_fopen((g_out_dir + "/index.txt").c_str(), "rb")) {
            char line[256];
            while (std::fgets(line, sizeof line, f)) {
                line[std::strcspn(line, "\r\n")] = 0;
                if (uint64_t k; KeyOf(line, &k)) g_written.insert(k), g_named.insert(line);
            }
            std::fclose(f);
        }
    }
    std::string name;
    for (char c : o.name) name += (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '.' ? c : '_';
    char key[17];
    std::snprintf(key, sizeof key, "%016llx", static_cast<unsigned long long>(o.key));
    std::string line = std::string(key) + " " + name;
    if (o.over) line += " a2";
    if (!g_written.count(o.key)) {
        /* 255 = 1.0, the game's 0x80; where it goes above that, 255 = 2.0 */
        for (uint32_t& c : o.px)
            c = (c & 0xffffff) | (!o.alpha ? 255u : o.over ? c >> 24 : std::min(255u, ((c >> 24) * 255 + 64) / 128)) << 24;
        const std::string path = g_out_dir + "/" + key + (name.empty() ? "" : "-" + name) + (o.over ? "-a2" : "") + ".png";
        const std::string part = path + ".part";     // (a quit or a lost card while it is written leaves no half picture under the name)
        std::FILE* f = xsg_mods_fopen(part.c_str(), "wb");
        if (!f) return;
        const bool ok = stbi_write_png_to_func([](void* ctx, void* data, int size) { std::fwrite(data, 1, size_t(size), static_cast<std::FILE*>(ctx)); },
                                               f, o.w, o.h, 4, o.px.data(), o.w * 4) != 0;
        if (std::fclose(f) != 0 || !ok || std::rename(part.c_str(), path.c_str()) != 0) { std::remove(part.c_str()); return; }
        g_written.insert(o.key);
    }
    if (g_named.insert(line).second)
        if (std::FILE* f = xsg_mods_fopen((g_out_dir + "/index.txt").c_str(), "ab")) std::fprintf(f, "%s\n", line.c_str()), std::fclose(f);
}

/* Watches the mods, and the files in use for being saved again; writes textures out */
void Watch() {
    unsigned seen = 0;
    uint64_t made_seen = 0;
    for (;;) {
        uint64_t made;
        MadeList(MadeDir(), nullptr, &made);
        if (const unsigned g = xsg_mods_gen(); g != seen || made != made_seen) {
            seen = g, made_seen = made;
            Files files;
            Scan(&files);
            std::lock_guard<std::mutex> l(g_lock);
            for (auto& [k, e] : files)
                if (const auto it = g_files.find(k); it != g_files.end()) e.used = it->second.used;
            g_files.swap(files);
            ++g_gen;
        } else {
            std::vector<std::pair<Slot, File>> used;
            {
                std::lock_guard<std::mutex> l(g_lock);
                for (const auto& [k, e] : g_files)
                    if (e.used) used.emplace_back(k, e.file);
            }
            bool changed = false;
            for (auto& [k, f] : used)
                if (const uint64_t st = Stamp(f.path); st != f.stamp) {
                    const Surface said = k.map == kSurface ? ReadSurface(f.path) : Surface();
                    std::lock_guard<std::mutex> l(g_lock);
                    if (const auto it = g_files.find(k); it != g_files.end() && it->second.file.path == f.path) it->second.file.stamp = st, it->second.surface = said, changed = true;
                }
            if (changed) ++g_gen;
        }
        for (;;) {
            Out o;
            {
                std::lock_guard<std::mutex> l(g_lock);
                if (g_out.empty()) break;
                o = std::move(g_out.front());
                g_out.pop_front();
            }
            Write(o);
        }
        std::unique_lock<std::mutex> l(g_lock);
        g_wake.wait_for(l, std::chrono::seconds(1), [] { return !g_out.empty(); });
    }
}

/* ---- Reading ------------------------------------------------------------------------------------------------------- */

std::vector<uint8_t> Whole(const std::string& path) {
    std::vector<uint8_t> d;
    std::FILE* f = xsg_mods_fopen(path.c_str(), "rb");
    if (!f) return d;
    uint8_t b[65536];
    for (size_t n; (n = std::fread(b, 1, sizeof b, f)) > 0 && d.size() < (512u << 20);) d.insert(d.end(), b, b + n);
    std::fclose(f);
    return d;
}

void Mipmaps(Read* r, std::vector<uint32_t> px, bool alpha, int cut, bool data) {
    for (auto& l : Levels(std::move(px), int(r->w), int(r->h), alpha, cut, data)) {
        r->levels.emplace_back(l.size() * 4);
        std::memcpy(r->levels.back().data(), l.data(), l.size() * 4);
    }
}

uint32_t U32(const std::vector<uint8_t>& d, size_t at) { uint32_t v; std::memcpy(&v, &d[at], 4); return v; }

void Dds(const std::vector<uint8_t>& d, Read* r, bool bc, bool alpha, int cut, bool data) {
    if (d.size() < 128 || U32(d, 4) != 124) { r->problem = "not a DDS file one can read"; return; }
    r->h = U32(d, 12), r->w = U32(d, 16);
    const uint32_t levels = std::max(1u, U32(d, 28)), pf = U32(d, 80), four = U32(d, 84), bits = U32(d, 88), red = U32(d, 92);
    size_t at = 128;
    int block = 0;                      /* bytes of a block of 4 x 4; 0: four bytes a texel */
    bool bgra = false;
    auto cc = [](const char* s) { return uint32_t(uint8_t(s[0])) | uint32_t(uint8_t(s[1])) << 8 | uint32_t(uint8_t(s[2])) << 16 | uint32_t(uint8_t(s[3])) << 24; };
    if ((pf & 4) && four == cc("DX10")) {
        if (d.size() < 148) { r->problem = "the DDS file ends early"; return; }
        at = 148;
        switch (U32(d, 128)) {          /* DXGI_FORMAT; the sRGB ones as the others: the game's colours are not linear either */
        case 71: case 72: r->format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK, block = 8; break;
        case 74: case 75: r->format = VK_FORMAT_BC2_UNORM_BLOCK, block = 16; break;
        case 77: case 78: r->format = VK_FORMAT_BC3_UNORM_BLOCK, block = 16; break;
        case 98: case 99: r->format = VK_FORMAT_BC7_UNORM_BLOCK, block = 16; break;
        case 28: case 29: break;
        case 87: case 91: bgra = true; break;
        default: r->problem = "a DDS format not read (BC1, BC2, BC3, BC7, RGBA8, BGRA8 are)"; return;
        }
    } else if (pf & 4) {
        if (four == cc("DXT1")) r->format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK, block = 8;
        else if (four == cc("DXT2") || four == cc("DXT3")) r->format = VK_FORMAT_BC2_UNORM_BLOCK, block = 16;
        else if (four == cc("DXT4") || four == cc("DXT5")) r->format = VK_FORMAT_BC3_UNORM_BLOCK, block = 16;
        else { r->problem = "a DDS format not read (BC1, BC2, BC3, BC7, RGBA8, BGRA8 are)"; return; }
    } else if ((pf & 0x40) && bits == 32 && (red == 0xff || red == 0xff0000)) {
        bgra = red == 0xff0000;
    } else {
        r->problem = "a DDS format not read (BC1, BC2, BC3, BC7, RGBA8, BGRA8 are)";
        return;
    }
    if (block && !bc) { r->problem = "this graphics card does not read BC: save it as PNG or RGBA8"; return; }
    if (!r->w || !r->h || r->w > 16384 || r->h > 16384) { r->problem = "a size of 0 or above 16384"; return; }
    for (uint32_t i = 0; i < std::min(levels, 15u); ++i) {
        const uint32_t w = std::max(1u, r->w >> i), h = std::max(1u, r->h >> i);
        const size_t n = block ? size_t((w + 3) / 4) * ((h + 3) / 4) * size_t(block) : size_t(w) * h * 4;
        if (at + n > d.size()) break;
        r->levels.emplace_back(d.begin() + ptrdiff_t(at), d.begin() + ptrdiff_t(at + n));
        if (bgra)
            for (size_t k = 0; k < n; k += 4) std::swap(r->levels.back()[k], r->levels.back()[k + 2]);
        at += n;
        if (w == 1 && h == 1) break;
    }
    if (r->levels.empty()) { r->problem = "the DDS file ends early"; return; }
    const bool whole = std::max(r->w >> (r->levels.size() - 1), r->h >> (r->levels.size() - 1)) <= 1;
    if (!block && !whole) {             /* what is missing is made; of a BC file only what it has is used */
        std::vector<uint32_t> px(size_t(r->w) * r->h);
        std::memcpy(px.data(), r->levels[0].data(), px.size() * 4);
        r->levels.clear();
        Mipmaps(r, std::move(px), alpha, cut, data);
    }
}

}  // namespace

void PackStart() {
    static bool started = false;
    if (!started) started = true, std::thread(Watch).detach();
}

uint32_t PackGen() { return g_gen.load(std::memory_order_relaxed); }

File PackFind(uint64_t key, int map) {
    std::lock_guard<std::mutex> l(g_lock);
    const auto it = g_files.find(Slot{key, map});
    if (it == g_files.end()) return {};
    it->second.used = true;
    return it->second.file;
}

Surface PackSurface(uint64_t key) {
    std::lock_guard<std::mutex> l(g_lock);
    const auto it = g_files.find(Slot{key, kSurface});
    if (it == g_files.end()) return {};
    it->second.used = true;
    return it->second.surface;
}
bool PackSurfaces() { return g_surfaces.load(std::memory_order_relaxed); }

Read PackRead(const std::string& path, int w, int h, bool bc, bool alpha, int cut, size_t max, bool data) {
    Read r;
    const auto d = Whole(path);
    if (d.size() >= 4 && !std::memcmp(d.data(), "DDS ", 4)) {
        Dds(d, &r, bc, alpha, cut, data);
    } else if (d.size() >= 8 && !std::memcmp(d.data(), "\x89PNG", 4)) {
        int pw = 0, ph = 0, n = 0;
        /* a small file may say it is huge: the size first, before gigabytes are taken for it */
        if (stbi_info_from_memory(d.data(), int(d.size()), &pw, &ph, &n) && (pw > 16384 || ph > 16384 || uint64_t(pw) * uint64_t(ph) > (1u << 26))) {
            r.problem = "larger than 8192 x 8192, or a side above 16384";
        } else if (uint8_t* px = stbi_load_from_memory(d.data(), int(d.size()), &pw, &ph, &n, 4)) {
            r.w = uint32_t(pw), r.h = uint32_t(ph);
            std::vector<uint32_t> v(size_t(pw) * size_t(ph));
            std::memcpy(v.data(), px, v.size() * 4);
            stbi_image_free(px);
            Mipmaps(&r, std::move(v), alpha, cut, data);
        } else {
            r.problem = std::string("the PNG cannot be read: ") + stbi_failure_reason();
        }
    } else {
        r.problem = d.empty() ? "it cannot be read" : "neither PNG nor DDS";
    }
    if (r.problem.empty() && uint64_t(r.w) * uint64_t(h) != uint64_t(r.h) * uint64_t(w)) {
        char b[96];
        std::snprintf(b, sizeof b, "%u x %u is not of the shape of the texture, %d x %d", r.w, r.h, w, h);
        r.problem = b;
    }
    if (!r.problem.empty()) r.levels.clear(), Log("%s: %s", path.c_str(), r.problem.c_str());
    size_t bytes = 0;
    for (const auto& l : r.levels) bytes += l.size();
    while (bytes > max && r.levels.size() > 1)      /* (a size smaller: a quarter) */
        bytes -= r.levels.front().size(), r.levels.erase(r.levels.begin()), r.w = std::max(1u, r.w / 2), r.h = std::max(1u, r.h / 2);
    return r;
}

void Dump(uint64_t key, const char* name, const std::vector<uint32_t>& px, int w, int h, bool alpha, bool over) {
    PackStart();
    std::lock_guard<std::mutex> l(g_lock);
    g_out.push_back({key, name ? std::string(name, strnlen(name, 64)) : std::string(), px, w, h, alpha, over});      /* (the block's 64 bytes need not end in a 0) */
    g_wake.notify_one();
}

}  // namespace eg::surface
