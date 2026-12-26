/* cache_trim DIR: the enhanced textures' cache kept under its limit (engine/eg_surface_trim.cpp), in an empty folder DIR, with files of
   1 MB that take no room on the disk.  The ones longest unused go, never one of this run, never one that is not the cache's own. */
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

#include "../gpu/engine/eg_surface_trim.h"

namespace fs = std::filesystem;
namespace xsgcfg { std::string Get(const char*) { return "256"; } }     /* [renderer] texture_cache, MB */

namespace {

int g_bad = 0;
void Want(bool ok, const char* what) {
    if (!ok) std::printf("cache_trim: %s\n", what), ++g_bad;
}
std::string Name(int i, const char* end = ".egs") {
    char n[40];
    std::snprintf(n, sizeof n, "%016x-004%s", i, end);
    return n;
}
void Make(const fs::path& p, uint64_t size, fs::file_time_type when) {
    std::FILE* f = std::fopen(p.string().c_str(), "wb");
    if (f) std::fclose(f);
    fs::resize_file(p, size);
    fs::last_write_time(p, when);
}
bool Wait(uint64_t at_most) {     /* until the sweep has counted, and come under at_most */
    for (int i = 0; i < 500; ++i) {
        const uint64_t b = eg::surface::CacheBytes();
        if (b && b <= at_most) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return std::fprintf(stderr, "usage: cache_trim DIR\n"), 2;
    const fs::path d = argv[1];
    std::error_code e;
    fs::remove_all(d, e);
    fs::create_directories(d);
    const auto now = fs::file_time_type::clock::now();
    const uint64_t mb = 1 << 20;
    for (int i = 0; i < 300; ++i) Make(d / Name(i), mb, now - std::chrono::hours(300 - i));     /* 0 the longest unused */
    Make(d / Name(1000, ".egs.part"), mb, now - std::chrono::hours(5));     /* a crash's */
    Make(d / Name(1001, ".egs.part"), mb, now + std::chrono::hours(1));     /* being written */
    Make(d / Name(0, ".egs.bak"), 64 * mb, now - std::chrono::hours(900));  /* not the cache's */
    Make(d / "mine.png", 64 * mb, now - std::chrono::hours(900));
    Make(d / Name(5), mb, now + std::chrono::hours(1));                      /* read by this run */

    eg::surface::TrimStart(d.string());
    Want(Wait(256 * mb), "the folder did not come under its limit");
    Want(!fs::exists(d / Name(0)) && !fs::exists(d / Name(4)), "the files longest unused are still there");
    Want(fs::exists(d / Name(5)), "a file this run read was removed");
    Want(fs::exists(d / Name(299)), "the newest file was removed");
    Want(!fs::exists(d / Name(1000, ".egs.part")), "a crash's half-written file is still there");
    Want(fs::exists(d / Name(1001, ".egs.part")), "a file being written was removed");
    Want(fs::exists(d / Name(0, ".egs.bak")) && fs::exists(d / "mine.png"), "a file that is not the cache's was removed");
    const uint64_t first = eg::surface::CacheBytes();

    /* more written in this run: over the limit, but all of it in use, so nothing of it goes */
    for (int i = 2000; i < 2080; ++i) Make(d / Name(i), mb, now + std::chrono::hours(1)), eg::surface::Stored(mb);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    int kept = 0;
    for (int i = 2000; i < 2080; ++i) kept += fs::exists(d / Name(i));
    Want(kept == 80, "a file this run wrote was removed");

    eg::surface::Used((d / Name(299)).string());
    Want(fs::last_write_time(d / Name(299)) >= now, "a file read is not marked as used");
    std::printf("cache_trim: %llu MB of at most 256 after the first look, %d of 80 new files kept: %s\n",
                static_cast<unsigned long long>(first / mb), kept, g_bad ? "FAILED" : "as it should be");
    fs::remove_all(d, e);
    return g_bad != 0;
}
