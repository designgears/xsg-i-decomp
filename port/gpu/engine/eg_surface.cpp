#include "eg_surface.h"

#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

#include "../menu/cfg.h"
#include "../pcui/sr.h"
#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif
#include "device.hpp"
#include "eg_ahead.h"
#include "eg_frame.h"
#include "eg_upload.h"

namespace eg::surface {
namespace {

void Log(const char* f, ...) __attribute__((format(printf, 1, 2)));
void Log(const char* f, ...) {
    char b[512];
    va_list a;
    va_start(a, f);
    std::vsnprintf(b, sizeof b, f, a);
    va_end(a);
    std::fprintf(stderr, "[surface] %s\n", b);
}

/* Pictures, or rectangles of them, with writing in them that the network would change (.work/proto/surface/keeptable.py) */
struct Keep { uint64_t key; int16_t x, y, w, h; };      /* w = 0: all of it */
const Keep kKeep[] = {
#include "eg_surface_keep.inc"
};

/* What the texels are, whatever file or address they came from */
uint64_t Key(const std::vector<uint32_t>& px, int w, int h) {
    constexpr uint64_t K = 0x9e3779b97f4a7c15ull;
    uint64_t x = (uint64_t(uint32_t(w)) << 32 | uint32_t(h)) ^ K;
    for (size_t i = 0; i < px.size(); i += 2) {
        const uint64_t v = px[i] | (i + 1 < px.size() ? uint64_t(px[i + 1]) << 32 : 0);
        x = (x ^ v) * K, x ^= x >> 32;
    }
    return x;
}

struct Made {
    uint32_t w = 0, h = 0;
    VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
    std::vector<std::vector<uint8_t>> levels;
    bool smooth = false;                        /* the original's mipmaps */
    File file;                                  /* read from it */
    int map = kPicture;                         /* the file is one of the texture's maps */
};

}  // namespace

struct Picture {
    uint64_t key = 0;
    int w = 0, h = 0;
    bool plain = false;                         /* repeats and clamps as a card does it */
    bool wrap[2] = {};
    bool larger = false;                        /* it may be enlarged */
    bool held = false;                          /* enlarged no more: it was, in sight, while the limit was passed */
    int cut = 0;                                /* the alpha the first draw with it tested against, 0: none that matters */
    Source source;
    Vulkan::ImageHandle smooth, better;
    std::atomic<uint32_t> used{0};
    std::atomic<bool> asked{false}, asked_smooth{false};
    size_t bytes = 0;                           /* of `better` */
    bool over = false;                          /* some alpha is above 1.0 */
    bool varies = false;                        /* not all alpha is the same */
    bool dumped = false;
    uint32_t file_gen = 0;                      /* of PackGen when `file` was looked for */
    File file;                                  /* a mod's that stands for it */
    Vulkan::ImageHandle filed;                  /* read from it */
    size_t filed_bytes = 0, file_max = 0;       /* file_max: what it may take on the card, 0: its share of Limit */
    bool reading = false, shrinking = false;    /* a read of the file is on its way; one to make it smaller */
    bool listed = false;                        /* in g_on_card */
    struct Map { File file; Vulkan::ImageHandle img; size_t bytes = 0; };
    Surface surface;                            /* what a mod says it is */
    Map maps[2];                                /* a mod's normals, metal and roughness (kNormals, kMetalRough), read from their files */
};

namespace {

Vulkan::Device* g_dev;
Vulkan::SamplerHandle g_sampler[2][2][2][2];    /* repeats in S, in T; with mipmaps; enlarged */
uint32_t g_tick = 1;
bool g_smooth, g_enhanced, g_dump, g_kinds;

void Settings() {
    static unsigned version = ~0u;
    if (version == xsgcfg::Version()) return;
    version = xsgcfg::Version();
    g_smooth = xsgcfg::Get("renderer.texture_filter") != "original";
    g_enhanced = xsgcfg::Get("renderer.textures") == "enhanced";
    g_dump = xsgcfg::Get("renderer.texture_dump") == "1";
    g_kinds = xsgcfg::Get("renderer.character_shading") != "0";
}

const Vulkan::Sampler& Sampler(bool s, bool t, bool levels, bool enlarged = false) {
    auto& have = g_sampler[s][t][levels][enlarged];
    if (!have) {
        Vulkan::SamplerCreateInfo i = {};
        i.mag_filter = i.min_filter = VK_FILTER_LINEAR;
        i.mipmap_mode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        i.address_mode_u = s ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        i.address_mode_v = t ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        i.address_mode_w = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        i.max_lod = levels ? VK_LOD_CLAMP_NONE : 0.0f;
        /* an enlarged texture half a mipmap softer: drawn as fine as the screen's pixels its sharper lines and see-through bars crawled in motion
           (railings, trees: 10 to 20 % more than the original's, ENGINE.md "Textures"), and close by it is still four times as fine */
        i.mip_lod_bias = enlarged ? 0.5f : 0.0f;
        if (levels && g_dev->get_device_features().enabled_features.samplerAnisotropy) {
            i.anisotropy_enable = VK_TRUE;
            i.max_anisotropy = std::min(16.0f, g_dev->get_gpu_properties().limits.maxSamplerAnisotropy);
        }
        have = g_dev->create_sampler(i);
    }
    return *have;
}

template <class T> Vulkan::ImageHandle Upload(uint32_t w, uint32_t h, VkFormat format, const std::vector<std::vector<T>>& levels) {
    auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(w, h, format);
    ci.levels = uint32_t(levels.size());
    std::vector<Vulkan::ImageInitialData> data;
    for (const auto& l : levels) data.push_back({l.data(), 0, 0});
    return upload::Image(*g_dev, ci, data.data());
}

/* ---- The thread ---------------------------------------------------------------------------------------- */

struct Job { std::weak_ptr<Picture> picture; bool looked = false; };    /* looked: it is not in the cache */
std::mutex& g_lock = *new std::mutex;            /* (the thread may still wait on them when the program ends) */
std::condition_variable& g_more = *new std::condition_variable;
std::vector<Job>& g_jobs = *new std::vector<Job>;
std::vector<std::pair<std::shared_ptr<Picture>, std::unique_ptr<Made>>> g_ready;     /* from the threads, until Tick takes them */

constexpr uint32_t kMagic = 0x31534745;         /* "EGS1": another way of making them needs another number */
std::string Folder() {
#ifdef _WIN32
    std::string d = XsgWinDir("LOCALAPPDATA");
    if (d.empty()) return d;
    d += "/xsg";
    mkdir(d.c_str(), 0755);
    d += "/cache";
#else
    const char *x = std::getenv("XDG_CACHE_HOME"), *home = std::getenv("HOME");
    std::string d = x && *x ? std::string(x) + "/xsg" : home ? std::string(home) + "/.cache/xsg" : std::string();
    if (d.empty()) return d;
#endif
    mkdir(d.c_str(), 0755);
    d += "/textures";
    mkdir(d.c_str(), 0755);
    return d;
}
std::string CacheFile(const Picture& p) {       /* its texels, and what else it is made by */
    static const std::string dir = Folder();
    const Source& s = p.source;
    char name[40];
    std::snprintf(name, sizeof name, "/%016llx-%03x.egs", static_cast<unsigned long long>(p.key),
                  unsigned(s.wrap_s) | unsigned(s.wrap_t) << 1 | unsigned(s.palette) << 2 | unsigned(s.alpha) << 3 | unsigned(p.cut) << 4);
    return dir.empty() ? dir : dir + name;
}
size_t LevelBytes(uint32_t w, uint32_t h, int level) { return size_t((std::max(1u, w >> level) + 3) / 4) * ((std::max(1u, h >> level) + 3) / 4) * 16; }

bool Load(const Picture& p, Made* m) {
    const std::string path = CacheFile(p);
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    uint32_t head[4];                           /* kMagic, width, height, levels: BC7 */
    bool ok = std::fread(head, 4, 4, f) == 4 && head[0] == kMagic && head[1] == uint32_t(4 * p.w) && head[2] == uint32_t(4 * p.h) && head[3] <= 13;
    if (ok) {
        m->w = head[1], m->h = head[2], m->format = VK_FORMAT_BC7_UNORM_BLOCK;
        for (uint32_t i = 0; i < head[3] && ok; ++i) {
            m->levels.emplace_back(LevelBytes(m->w, m->h, int(i)));
            ok = std::fread(m->levels.back().data(), 1, m->levels.back().size(), f) == m->levels.back().size();
        }
    }
    std::fclose(f);
    if (ok && !m->levels.empty()) Used(path);
    return ok && !m->levels.empty();
}
void Store(const Picture& p, const Made& m) {
    const std::string path = CacheFile(p), part = path + ".part";
    if (path.empty()) return;
    std::FILE* f = std::fopen(part.c_str(), "wb");
    if (!f) return;
    const uint32_t head[4] = {kMagic, m.w, m.h, uint32_t(m.levels.size())};
    bool ok = std::fwrite(head, 4, 4, f) == 4;
    uint64_t bytes = sizeof head;
    for (const auto& l : m.levels) ok = ok && std::fwrite(l.data(), 1, l.size(), f) == l.size(), bytes += l.size();
    ok = std::fclose(f) == 0 && ok;
    if (ok) std::remove(path.c_str());          /* (Windows does not rename onto a file) */
    if (!ok || std::rename(part.c_str(), path.c_str())) std::remove(part.c_str());
    else Stored(bytes);
}

std::string Weights() {                         /* as pcui/art.cpp AssetPath */
    const std::string rel = "sr/animevideov3-x4.f16";
    std::vector<std::string> dirs;
#ifdef XSG_ASSETS_DIR
    if (*XSG_ASSETS_DIR) dirs.push_back(XSG_ASSETS_DIR "/");
#endif
    if (const char* a = std::getenv("APPDIR"); a && *a) dirs.push_back(std::string(a) + "/usr/share/xsg/");
#ifdef XSG_GPU_SDL
    if (const char* b = SDL_GetBasePath(); b && *b) dirs.push_back(std::string(b) + "../share/xsg/"), dirs.push_back(std::string(b) + "share/xsg/");
#endif
    struct stat st;
    for (const auto& d : dirs)
        if (stat((d + rel).c_str(), &st) == 0) return d + rel;
    return rel;
}

bool Make(const Picture& p, bool packed, Made* m) {
    std::vector<Rect> keep;
    for (auto k = std::lower_bound(std::begin(kKeep), std::end(kKeep), p.key, [](const Keep& a, uint64_t b) { return a.key < b; }); k != std::end(kKeep) && k->key == p.key; ++k)
        keep.push_back({k->x, k->y, k->w, k->h});
    const auto t0 = std::chrono::steady_clock::now();
    auto big = Enlarge(p.source, keep);
    if (big.empty()) {
        static bool said = false;
        if (!said) Log("nothing is enlarged: %s cannot be read", Weights().c_str());
        said = true;
        return false;
    }
    m->w = uint32_t(4 * p.w), m->h = uint32_t(4 * p.h);
    double error = 0, rest = 0;
    int w = 4 * p.w, h = 4 * p.h;
    for (const auto& l : Levels(std::move(big), w, h, p.source.alpha, p.cut)) {
        if (packed) {
            m->levels.push_back(Pack(l, w, h, m->levels.empty() ? &error : &rest));
        } else {
            m->levels.emplace_back(l.size() * 4);
            std::memcpy(m->levels.back().data(), l.data(), l.size() * 4);
        }
        w = std::max(1, w / 2), h = std::max(1, h / 2);
    }
    if (packed) m->format = VK_FORMAT_BC7_UNORM_BLOCK;
    Log("%016llx: %d x %d made in %.0f ms, packed to %.1f dB", static_cast<unsigned long long>(p.key), p.w, p.h,
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), 10 * std::log10(65025.0 / std::max(1e-3, error / (64.0 * p.w * p.h))));
    return true;
}

void Work(bool packed) {
    Behind();
    for (;;) {
        Job job;
        std::shared_ptr<Picture> p;
        {
            std::unique_lock<std::mutex> l(g_lock);
            g_more.wait(l, [] { return !g_jobs.empty(); });
            /* what the cache may have first, then what is in the picture, the largest first */
            size_t best = 0;
            uint64_t order = 0;
            for (size_t i = 0; i < g_jobs.size(); ++i)
                if (const auto q = g_jobs[i].picture.lock())
                    if (const uint64_t o = uint64_t(!g_jobs[i].looked) << 62 | uint64_t(q->used.load(std::memory_order_relaxed) / 16) << 24 | uint64_t(q->w * q->h); o > order) order = o, best = i, p = q;
            if (!p) { g_jobs.clear(); continue; }
            job = g_jobs[best];
            g_jobs[best] = std::move(g_jobs.back());
            g_jobs.pop_back();
        }
        ahead::Nap();
        Enter();
        struct Out { ~Out() { Leave(); } } out;
        auto m = std::make_unique<Made>();
        if (!job.looked && !(packed && Load(*p, m.get()))) {
            job.looked = true;
            std::lock_guard<std::mutex> l(g_lock);
            g_jobs.push_back(std::move(job));
            continue;
        }
        if (job.looked && !(packed && Load(*p, m.get()))) {     /* (it may have been made for another draw meanwhile) */
            *m = {};
            if (!Make(*p, packed, m.get())) continue;
            if (packed) Store(*p, *m);
        }
        std::lock_guard<std::mutex> l(g_lock);
        g_ready.emplace_back(std::move(p), std::move(m));
    }
}

/* The mipmaps of the originals and the mods' files, on threads of their own and not behind the network's work: a new room has hundreds,
   and made while drawing the mipmaps took 4 to 8 ms of a picture.  Until they are there the original is drawn as it is. */
struct Side { std::weak_ptr<Picture> picture; File file; size_t max = 0; int map = kPicture; };     /* file.path "": the mipmaps */
std::condition_variable& g_more_side = *new std::condition_variable;
std::deque<Side>& g_side = *new std::deque<Side>;

void SideWork(bool bc) {
    for (;;) {
        Side job;
        std::shared_ptr<Picture> p;
        {
            std::unique_lock<std::mutex> l(g_lock);
            g_more_side.wait(l, [] { return !g_side.empty(); });
            job = std::move(g_side.front());
            g_side.pop_front();
            p = job.picture.lock();
        }
        if (!p) continue;
        ahead::Nap();
        auto m = std::make_unique<Made>();
        if (job.file.path.empty()) {
            m->w = uint32_t(p->w), m->h = uint32_t(p->h), m->smooth = true;
            for (auto& l : Levels(p->source.px, p->w, p->h, p->source.alpha, p->cut)) {
                m->levels.emplace_back(l.size() * 4);
                std::memcpy(m->levels.back().data(), l.data(), l.size() * 4);
            }
        } else {
            /* the file's alpha is 255 = 1.0, the cut the game's (0x80 = 1.0); a map's texels are numbers, its alpha is not seen */
            const bool map = job.map != kPicture;
            auto r = PackRead(job.file.path, p->w, p->h, bc, !map && p->source.alpha, map ? 0 : p->over ? p->cut : std::min(255, (p->cut * 255 + 64) / 128), job.max, map);
            m->w = r.w, m->h = r.h, m->format = r.format, m->levels = std::move(r.levels), m->file = std::move(job.file), m->map = job.map;
        }
        std::lock_guard<std::mutex> l(g_lock);
        g_ready.emplace_back(std::move(p), std::move(m));
    }
}

size_t Limit();
void AskSide(const std::shared_ptr<Picture>& p, const File& file, int map = kPicture) {
    static bool started = false;
    if (!started) {
        started = true;
        const bool bc = g_dev->get_device_features().enabled_features.textureCompressionBC == VK_TRUE;
        for (int n = std::clamp(int(std::thread::hardware_concurrency()) / 4, 1, 3); n > 0; --n) std::thread(SideWork, bc).detach();
    }
    if (!file.path.empty() && map == kPicture) p->reading = true;
    std::lock_guard<std::mutex> l(g_lock);
    if (file.path.empty()) g_side.push_front({p, file});     /* (mipmaps are quick: they go first) */
    else g_side.push_back({p, file, map == kPicture && p->file_max ? p->file_max : Limit() / 64, map});       /* (at most 16 MB a texture with 8 GB on the card) */
    g_more_side.notify_one();
}

/* What files have to do with it: written out, or one of a mod's in its place */
void Files(const std::shared_ptr<Picture>& p, const char* name) {
    if (g_dump && !p->dumped) p->dumped = true, Dump(p->key, name, p->source.px, p->w, p->h, p->source.alpha, p->over);
    const uint32_t gen = PackGen();
    if (p->file_gen == gen) return;
    p->file_gen = gen;
    p->surface = PackSurface(p->key);
    if (p->surface.kind == kHair && p->cut != kHairCore) {     /* its strands' alpha is seen whatever part it hangs on, and far away as much of it covers */
        p->source.alpha = true, p->cut = kHairCore;
        p->smooth.reset(), p->asked_smooth = false, p->file = {};
    }
    for (int k = 0; k < 2; ++k) {
        Picture::Map& m = p->maps[k];
        const File f = PackFind(p->key, kNormals + k);
        if (f.path == m.file.path && f.stamp == m.file.stamp) continue;
        m.file = f;
        if (f.path.empty()) m.img.reset();
        else AskSide(p, f, kNormals + k);
    }
    const File f = PackFind(p->key);
    if (f.path == p->file.path && f.stamp == p->file.stamp) return;
    p->file = f;
    if (f.path.empty()) p->filed.reset(), p->reading = false;
    else AskSide(p, f);
}

/* At the first picture with textures = enhanced, not at the first texture to enlarge: the network's programs are then made while the title stands */
void Start() {
    static bool started = false;
    if (started) return;
    started = true;
    const std::string weights = Weights();
    pcui::SrInit(weights);
    if (!NetStart(*g_dev, weights.c_str())) Log("the card does not enlarge, the processor does");
    TrimStart(Folder());
    for (int n = 0; n < 32; ++n)
        std::thread(Work, g_dev->get_device_features().enabled_features.textureCompressionBC == VK_TRUE).detach();
}

void Ask(const std::shared_ptr<Picture>& p) {
    Start();
    std::lock_guard<std::mutex> l(g_lock);
    g_jobs.push_back({p, false});
    g_more.notify_one();
}

/* ---- What is on the card ------------------------------------------------------------------------------- */

std::vector<std::weak_ptr<Picture>> g_on_card;      /* what has `better` or `filed` */
size_t g_bytes;
int g_shrinking;                                    /* files being read again smaller */

size_t Limit() {
    static size_t limit = 0;
    if (!limit) {
        VkDeviceSize card = 0;
        const auto& mem = g_dev->get_memory_properties();
        for (uint32_t i = 0; i < mem.memoryHeapCount; ++i)
            if (mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) card = std::max(card, mem.memoryHeaps[i].size);
        limit = size_t(std::min<VkDeviceSize>(1ull << 30, card / 8));
    }
    return limit;
}
void List(const std::shared_ptr<Picture>& p) {
    if (!p->listed) p->listed = true, g_on_card.push_back(p);
}
void Trim() {
    g_bytes = 0;
    std::vector<std::shared_ptr<Picture>> have;
    for (const auto& w : g_on_card)
        if (auto p = w.lock()) {
            const size_t maps = (p->maps[0].img ? p->maps[0].bytes : 0) + (p->maps[1].img ? p->maps[1].bytes : 0);
            if (p->better || p->filed || maps) g_bytes += (p->better ? p->bytes : 0) + (p->filed ? p->filed_bytes : 0) + maps, have.push_back(std::move(p));
            else p->listed = false;
        }
    std::sort(have.begin(), have.end(), [](const auto& a, const auto& b) { return a->used < b->used; });
    g_on_card.clear();
    for (auto& p : have) {
        const bool unseen = g_tick - p->used > 300;
        if (unseen && p->better && (g_bytes > Limit() || !g_enhanced)) {
            g_bytes -= p->bytes;
            p->better.reset(), p->asked = false;        // (when it is drawn again it comes from the cache)
        }
        if (unseen && p->filed && g_bytes > Limit()) {
            g_bytes -= p->filed_bytes;
            p->filed.reset(), p->filed_bytes = 0;
            p->file = {}, p->file_gen = 0;              // (when it is drawn again it is read again)
        }
        for (Picture::Map& m : p->maps)
            if (unseen && m.img && g_bytes > Limit()) g_bytes -= std::min(g_bytes, m.bytes), m.img.reset(), m.file = {}, p->file_gen = 0;
        if (p->better || p->filed || p->maps[0].img || p->maps[1].img) g_on_card.push_back(p);
        else p->listed = false;
    }
    /* Still above it with only what is in sight: the largest enlarged ones go back to the original, and stay so */
    if (g_bytes > Limit()) {
        std::vector<std::shared_ptr<Picture>> large;
        for (const auto& w : g_on_card)
            if (auto p = w.lock(); p && p->better) large.push_back(std::move(p));
        std::sort(large.begin(), large.end(), [](const auto& a, const auto& b) { return a->bytes > b->bytes; });
        for (size_t i = 0; g_bytes > Limit() && i < large.size(); ++i) {
            auto& p = large[i];
            g_bytes -= p->bytes;
            p->better.reset(), p->held = true;
        }
    }
    /* ... then the largest files are read again a size smaller, and stay so */
    if (g_bytes <= Limit() || g_shrinking) return;
    std::vector<std::shared_ptr<Picture>> files;
    for (const auto& w : g_on_card)
        if (auto p = w.lock(); p && p->filed && !p->reading && p->filed_bytes > 64 * 1024) files.push_back(std::move(p));
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a->filed_bytes > b->filed_bytes; });
    for (size_t over = g_bytes - Limit(), i = 0; over && i < files.size(); ++i) {
        auto& p = files[i];
        p->file_max = p->filed_bytes / 2, p->shrinking = true, ++g_shrinking;
        AskSide(p, p->file);
        over -= std::min(over, p->filed_bytes * 3 / 4);
    }
}

}  // namespace

std::shared_ptr<Picture> Texels(const std::vector<uint32_t>& px, const Image& image, uint64_t tex0, uint64_t clamp, bool model) {
    auto p = std::make_shared<Picture>();
    p->w = image.w, p->h = image.h;
    p->key = Key(px, image.w, image.h);
    p->over = image.over;
    p->plain = true;
    for (uint32_t k = 0; k < 2; ++k) {
        const uint32_t mode = Bits(clamp, 2 * k, 2), mask = Bits(clamp, 4 + 20 * k, 10), first = Bits(clamp, 14 + 20 * k, 10);
        const uint32_t size = 1u << std::min(10u, Bits(tex0, 26 + 4 * k, 4));
        p->wrap[k] = mode == 0 || mode == 3;
        /* (S & MSK) | FIX is a repeat when the mask is whole and FIX lies on a multiple of it */
        if (mode == 3 && ((mask & (mask + 1)) || (first & mask))) p->plain = false;
        /* a texture that says it has one texel: whatever CLAMP names, the GS does not come further */
        if (size == 1) p->plain = false;
    }
    const auto [low, high] = std::minmax_element(px.begin(), px.end(), [](uint32_t a, uint32_t b) { return a >> 24 < b >> 24; });
    p->varies = (*low >> 24) != (*high >> 24);
    if (!model) return p;
    p->source.w = p->w, p->source.h = p->h;
    p->source.wrap_s = p->wrap[0], p->source.wrap_t = p->wrap[1];
    p->source.palette = Bits(tex0, 20, 6) >= 0x13;
    p->source.px = px;
    if (std::max(p->w, p->h) <= 16 || (*high >> 24) > 0x80 || !p->plain) return p;
    uint32_t seen[2] = {px[0], px[0]};
    for (const uint32_t c : px) {
        if (c == seen[0] || c == seen[1]) continue;
        if (seen[1] != seen[0]) { p->larger = true; break; }
        seen[1] = c;
    }
    const auto k = std::lower_bound(std::begin(kKeep), std::end(kKeep), p->key, [](const Keep& a, uint64_t b) { return a.key < b; });
    if (k != std::end(kKeep) && k->key == p->key && !k->w) p->larger = false;
    return p;
}

void Fit(Vulkan::Device& dev, Picture& p, const State& s) {
    g_dev = &dev;
    const bool tests = Bits(s.test, 0, 1) && Bits(s.test, 1, 3) >= 4, tcc = Bits(s.tex0, 34, 1);
    const uint32_t ref = Bits(s.test, 4, 8);
    p.source.alpha = tcc && p.varies && (Bits(s.prim, 6, 1) || tests);
    if (p.source.alpha && tests && !Bits(s.prim, 6, 1) && ref >= 16) p.cut = int(ref);
}

Surface Of(const std::shared_ptr<Picture>& p, const char* name) {
    Settings();
    if (!g_kinds || !p || !p->plain || p->source.px.empty() || !PackSurfaces()) return {};
    Files(p, name);
    return p->surface;
}

Look Get(const std::shared_ptr<Picture>& p, const State& s, int32_t* mode, float pic[4], const char* name) {
    Settings();
    if (!p || !p->plain) return {};
    if (!p->source.px.empty()) Files(p, name);
    Look look;
    if (g_kinds) look.surface = p->surface;
    if (p->maps[0].img || p->maps[1].img || look.surface.kind) {     /* whatever draws the colour: they are read by the image's own texels (eg_part.frag Maps) */
        p->used.store(g_tick, std::memory_order_relaxed);
        look.normals = p->maps[0].img, look.metal_rough = p->maps[1].img;
        if (!g_kinds && p->surface.kind && p->surface.kind != kCloth) look.metal_rough = {};      /* (their blue is no metal) */
        look.map_sampler = &Sampler(p->wrap[0], p->wrap[1], true);
        *mode |= int32_t(look.normals ? 1u << 15 : 0) | int32_t(look.metal_rough ? 1u << 16 : 0) | int32_t(uint32_t(look.surface.kind) << 17) |
                 int32_t(look.metal_rough && look.surface.occlusion ? 1u << 20 : 0);
        pic[0] = 1.0f / float(p->w), pic[1] = 1.0f / float(p->h);
    }
    if (p->filed) {
        p->used.store(g_tick, std::memory_order_relaxed);
        look.img = p->filed;
        look.sampler = &Sampler(p->wrap[0], p->wrap[1], true);
        *mode |= 1 << 11;
        pic[0] = 1.0f / float(p->w), pic[1] = 1.0f / float(p->h), pic[2] = p->over ? 1.0f : 128.0f / 255.0f, pic[3] = 0;     /* (255 = 1.0, or 2.0) */
        return look;
    }
    if ((!g_smooth && !g_enhanced) || !Bits(s.tex1, 5, 1)) return look;
    p->used.store(g_tick, std::memory_order_relaxed);
    if (g_enhanced && p->larger && !p->held && p->file.path.empty()) {     /* (a mod's file is on its way: not enlarged for nothing) */
        if (p->better) look.img = p->better;
        else if (g_bytes < Limit() && !p->asked.exchange(true)) Ask(p);     /* (at the limit, none more) */
    }
    if (!look.img) {
        if (!g_smooth || p->source.px.empty()) return look;
        if (!p->smooth) {
            if (!p->asked_smooth.exchange(true)) AskSide(p, {});
            return look;
        }
        look.img = p->smooth;
    }
    look.sampler = &Sampler(p->wrap[0], p->wrap[1], g_smooth, look.img == p->better);
    *mode |= 1 << 11;
    pic[0] = 1.0f / float(p->w), pic[1] = 1.0f / float(p->h), pic[2] = 1, pic[3] = 0;
    return look;
}

namespace {

/* What has come onto the card (Tick) */
void Took(const std::shared_ptr<Picture>& p, const Made& m, Vulkan::ImageHandle img) {
    size_t bytes = 0;
    for (const auto& l : m.levels) bytes += l.size();
    if (m.map != kPicture) {
        Picture::Map& to = p->maps[m.map - kNormals];
        if (m.file.path != to.file.path || m.file.stamp != to.file.stamp) return;      /* (the mods have changed it meanwhile) */
        g_bytes -= std::min(g_bytes, to.img ? to.bytes : 0);
        to.img = std::move(img), to.bytes = to.img ? bytes : 0;
        g_bytes += to.bytes;
        if (to.img) List(p);
        return;
    }
    if (m.smooth || !m.file.path.empty()) {
        const bool current = m.file.path == p->file.path && m.file.stamp == p->file.stamp;      /* (not a file the mods have changed meanwhile) */
        if (m.smooth) {
            p->smooth = std::move(img);
            return;
        }
        if (p->shrinking) p->shrinking = false, --g_shrinking;
        if (!current) return;
        p->reading = false;
        g_bytes -= std::min(g_bytes, p->filed ? p->filed_bytes : 0);
        p->filed = std::move(img);              /* (none for one that cannot be read: the original) */
        p->filed_bytes = p->filed ? bytes : 0;
        g_bytes += p->filed_bytes;
        if (p->filed) List(p);
        return;
    }
    if (p->held) return;                        /* (asked for before it was sent back) */
    p->better = std::move(img);
    p->bytes = bytes;
    g_bytes += p->bytes;
    List(p);
}

/* On their way to the card, on the threads of eg_ahead.h: the picture that draws does not wait for the copies */
struct Coming { std::shared_ptr<Picture> p; std::unique_ptr<Made> m; Vulkan::ImageHandle img; ahead::Handle job; };
std::vector<std::unique_ptr<Coming>> g_coming;

}  // namespace

void Tick(Vulkan::Device& dev) {
    ++g_tick;
    g_dev = &dev;
    PackStart();
    Settings();
    if (g_enhanced) Start();
    NetTick();
    for (auto it = g_coming.begin(); it != g_coming.end();)
        if (Coming& c = **it; ahead::Done(c.job)) Took(c.p, *c.m, std::move(c.img)), it = g_coming.erase(it);
        else ++it;
    size_t left = 4u << 20;                     /* bytes a picture may send to the card */
    while (left) {
        auto c = std::make_unique<Coming>();
        {
            std::lock_guard<std::mutex> l(g_lock);
            if (g_ready.empty()) break;
            c->p = std::move(g_ready.back().first), c->m = std::move(g_ready.back().second);
            g_ready.pop_back();
        }
        size_t bytes = 0;
        for (const auto& l : c->m->levels) bytes += l.size();
        left -= std::min(left, bytes);
        c->job = ahead::Run(~0ull, [c = c.get()] {
            if (!c->m->levels.empty()) c->img = Upload(c->m->w, c->m->h, c->m->format, c->m->levels);
        });
        g_coming.push_back(std::move(c));
    }
    if (g_tick % 128 == 0 || (g_bytes > Limit() && g_tick % 8 == 0)) Trim();
}

}  // namespace eg::surface
