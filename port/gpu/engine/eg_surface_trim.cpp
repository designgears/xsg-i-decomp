/*
 * The enhanced textures' cache kept under [renderer] texture_cache (MB).  All the game's pictures come to about 1.35 GB
 * (RENDER2_SURFACE.md), but each new way of making them (kMagic) leaves the old files behind, and a crash leaves its .part: without a
 * limit the folder only grows.  A file read is touched, so its time says when it was last used; the ones longest unused go first.
 * Never one this run has read or written, and never a file whose name is not one of ours.
 */
#include "eg_surface_trim.h"

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <pthread.h>
#else
#include <sys/resource.h>
#endif

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../menu/cfg.h"

namespace eg::surface {
namespace {

namespace fs = std::filesystem;

std::atomic<uint64_t> g_bytes{0};
std::atomic<bool> g_counted{false};
std::mutex& g_mu = *new std::mutex;                    /* (never destroyed: the thread waits on them until the end) */
std::condition_variable& g_cv = *new std::condition_variable;
bool g_due = false;
uint64_t g_written = 0;                         /* since the last look; under g_mu */
fs::file_time_type g_since;                     /* this run's start: what is as new is in use */

bool Hex(const std::string& s, size_t at, size_t n) {
    for (size_t i = at; i < at + n; ++i)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
    return true;
}
/* CacheFile's names: 16 hex digits, '-', 3, ".egs"; with ".part" while one is written */
bool Ours(const std::string& n, bool* part) {
    *part = n.size() == 29 && n.compare(24, 5, ".part") == 0;
    return (n.size() == 24 || *part) && Hex(n, 0, 16) && n[16] == '-' && Hex(n, 17, 3) && n.compare(20, 4, ".egs") == 0;
}

void Sweep(const fs::path& dir) {
    struct One { fs::path path; fs::file_time_type when; uint64_t size; };
    std::vector<One> all;
    uint64_t sum = 0;
    std::error_code e;
    for (fs::directory_iterator it(dir, e), end; !e && it != end; it.increment(e)) {
        bool part;
        if (!Ours(it->path().filename().string(), &part) || !it->is_regular_file(e)) continue;
        const auto when = it->last_write_time(e);
        const uint64_t size = it->file_size(e);
        if (e) { e.clear(); continue; }
        /* a .part this run is not writing is left from a run that ended while it wrote */
        if (part && when < g_since) { fs::remove(it->path(), e); e.clear(); continue; }
        sum += size;
        if (!part) all.push_back({it->path(), when, size});
    }
    const uint64_t cap = Cap();
    if (sum > cap) {
        std::sort(all.begin(), all.end(), [](const One& a, const One& b) { return a.when < b.when; });
        const uint64_t to = cap / 10 * 9;       /* a little under, so that it is not looked at again after each new file */
        size_t gone = 0;
        for (const One& o : all) {
            if (sum <= to || o.when >= g_since) break;
            if (fs::last_write_time(o.path, e) >= g_since || e) { e.clear(); continue; }     /* (read meanwhile) */
            if (fs::remove(o.path, e)) sum -= o.size, ++gone;
            e.clear();
        }
        std::fprintf(stderr, "[surface] the cache folder had more than %llu MB: %zu files that were longest unused removed, %llu MB left\n",
                     static_cast<unsigned long long>(cap >> 20), gone, static_cast<unsigned long long>(sum >> 20));
    }
    g_bytes.store(sum);
    g_counted.store(true);
}

}  // namespace

void Behind() {
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_IDLE);
#elif defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);    /* (setpriority would slow the whole program there) */
#else
    setpriority(PRIO_PROCESS, 0, 19);                       /* (0: this thread alone, on Linux) */
#endif
}

uint64_t Cap() {
    const long mb = std::strtol(xsgcfg::Get("renderer.texture_cache").c_str(), nullptr, 10);
    return uint64_t(std::clamp(mb, 256L, 1L << 20)) << 20;
}
uint64_t CacheBytes() { return g_counted.load() ? g_bytes.load() : 0; }

void TrimStart(const std::string& dir) {
    static bool started = false;
    if (started || dir.empty()) return;
    started = true;
    g_since = fs::file_time_type::clock::now();
    std::thread([d = fs::path(dir)] {
        Behind();
        for (;;) {
            Sweep(d);
            std::unique_lock<std::mutex> l(g_mu);
            g_cv.wait(l, [] { return g_due; });
            g_due = false;
        }
    }).detach();
}

void Stored(uint64_t bytes) {
    g_bytes.fetch_add(bytes);
    std::lock_guard<std::mutex> l(g_mu);
    if ((g_written += bytes) < (64u << 20)) return;
    g_written = 0, g_due = true;
    g_cv.notify_one();
}

void Used(const std::string& path) {
    std::error_code e;
    fs::last_write_time(path, fs::file_time_type::clock::now(), e);
}

}  // namespace eg::surface
