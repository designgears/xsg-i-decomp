/*
 * xsg-gpu: the hardware GS renderer process (Stage 9, port/docs/STAGE9_GPU.md).
 *
 * A native 64-bit executable spawned by the 32-bit game (gs_bridge.cpp) with
 * the shared memory of port/runtime/gpu_ipc.h on fd 3.  It consumes the
 * command ring in order and drives paraLLEl-GS (LGPLv3+, linked only here):
 *
 *   GPU_MSG_GIF        GSInterface::gif_transfer(path, data, size)
 *   GPU_MSG_PRIV       the privileged register file (PrivRegisterState)
 *   GPU_MSG_VSYNC      GSInterface::flush() + vsync(), present, stream
 *   GPU_MSG_READ_VRAM  map_vram_read(0, 4 MB) -> reply area
 *   GPU_MSG_READ_FIFO  read_transfer_fifo(n) -> reply area
 *
 * Settings: settings.ini only (port/docs/MENU.md; the file is
 * ~/.config/xsg/settings.ini or $XSG_CONFIG, inherited from the game), read
 * by menu/cfg.cpp from the shared table port/runtime/xsg_settings_table.h:
 *   [display]  fullscreen, window_scale, present, aspect, scale_mode, filter, widescreen, crt*, frame_rate (live)
 *   [renderer] engine, ssaa, ssaa_textures, hires_scanout, native_scale, gpu, ...
 *   [debug]    headless, vulkan_validation, pmode_raw, input_test, ...
 * The in-game menu (F1, menu/menu.cpp) edits all of them.
 * Keyboard/gamepad input: xsg_input.cpp, port/docs/STAGE10_INPUT.md.
 * Command line (from the game): [fd] [--stream=FIFO], the 512x448 RGB24 live
 * stream ([debug] stream) when the game does not run the soft GS itself.
 */
#include "gpu_ipc.h"
#include "alive.h"
#include "bye.h"
#include "deck.h"
#include "lost.h"
#include "frame_rate.h"
#include "monitor.h"
#include "once.h"
#include "xsg_lang.h"
#include "xsg_input.h"
#include "engine/eg.h"
#include "engine/eg_ahead.h"
#include "engine/eg_card.h"
#include "engine/eg_hdr.h"
#include "engine/eg_picture.h"
#include "engine/eg_warm.h"
#include "drawn_by.h"
#include "picture_shape.h"
#include "glyphs.h"
#include "ui/art.h"
#include "ui/hud.h"
#include "ui/pointer.h"
#include "gpu_prof.h"
#include "still_sides.h"
#include "audio.h"
#include "pcui/art.h"
#include "pcui/crash.h"
#include "message.h"
#include "pcui/pcui.h"
#include "menu/cfg.h"
#include "menu/menu.h"

namespace {
const uint32_t kCrtVert[] = {
#include "crt.vert.inc"
};
const uint32_t kCrtFrag[] = {
#include "crt.frag.inc"
};
}  // namespace

#include "context.hpp"
#include "device.hpp"
#include "thread_id.hpp"
#include "thread_name.hpp"
#include "wsi.hpp"

/* The longest Granite's WSI waits for a swapchain image (the CMakeLists.txt patch to
   wsi.cpp): bounded unless the present mode is FIFO, so a compositor that holds the
   images skips a present rather than stalling the renderer thread and with it the
   game's ring (#3). */
extern "C" unsigned long long xsg_wsi_acquire_timeout_ns;
unsigned long long xsg_wsi_acquire_timeout_ns = ~0ull;
extern int xsg_wsi_async_present;   // Granite's WSI (CMakeLists.txt): presents on a thread of their own
extern std::atomic<bool> xsg_wsi_present_failed;   // ... which had one that failed (a window that changed its size)
/* paraLLEl-GS does not advance the device's frame contexts at its flushes (the CMakeLists.txt patch):
   Renderer::AdvanceFrame / Present do, once a vsync. */
extern "C" int xsg_pgs_manual_frames;
int xsg_pgs_manual_frames = 1;
/* Which paraLLEl-GS shader variants to compile at start (the CMakeLists.txt patch): the sampling rates
   [renderer] ssaa uses, and none with SCANMSK, which the game never sets. */
extern "C" int xsg_pgs_precompile(unsigned sample_x_log2, unsigned sample_y_log2, int scanmsk) {
    int ssaa = xsgcfg::GetInt("renderer.ssaa"), log2 = 0;
    while (ssaa > 1) { ssaa >>= 1; log2++; }
    return !scanmsk && int(sample_x_log2 + sample_y_log2) <= log2;
}
#ifdef _WIN32
#include "../runtime/win32/xsg_pcores.h"
#endif
void xsg_wsi_nap() { xsgrate::SleepFor(500000); }  // ... waiting for the window's next image ([display] frame_rate)
#include "gs_interface.hpp"
#include "ps2host/gs.h"

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#endif

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <deque>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#ifdef __APPLE__
#include "xsg_mac_ipc.h"   // port/runtime: the futex of Linux
#include "mac.h"
#elif !defined(_WIN32)
#include <linux/futex.h>
#endif
#include <algorithm>
#include <memory>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <thread>
#include <vector>
#ifdef _WIN32
#include "xsg_win32_ipc.h"   // port/runtime: the cross-process wait/wake (named events)
#else
#include <sys/mman.h>
#ifndef __APPLE__
#include <sys/prctl.h>
#include <sys/syscall.h>
#endif
#include <unistd.h>
#include <sys/wait.h>
#include <spawn.h>
#endif

// File-local stb_image_write (static): the menu's screenshots and test shots.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#pragma GCC diagnostic pop

using namespace ParallelGS;

namespace {

GpuShm* shm;
#ifdef _WIN32
/* The game, from --parent=<pid>: getppid() below answers its pid while it runs and 0 once it
   has exited, so the "game went away" checks read as on Linux. */
unsigned long g_parent;
HANDLE g_parent_h;
unsigned long getppid() {
    return g_parent_h && WaitForSingleObject(g_parent_h, 0) == WAIT_OBJECT_0 ? 0 : g_parent;
}
#else
pid_t g_parent;
#endif
uint8_t* ring;
uint8_t* reply;
const char* g_why;   // why Init failed, in the player's words: the game shows it (GpuCrash::why, gpu_stop.cpp)

void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void Log(const char* fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    std::fprintf(stderr, "[xsg-gpu] %s\n", b);
}

long Futex(volatile uint32_t* addr, int op, uint32_t val, const timespec* ts) {
#ifdef _WIN32
    return xsg_w32_futex(addr, op, val, ts);
#elif defined(__APPLE__)
    return xsg_mac_futex(addr, op, val, ts);
#else
    return syscall(SYS_futex, (uint32_t*)addr, op, val, ts, nullptr, 0);
#endif
}


/* ---------------------------------------------------------------- GS memory decode
   The displayed pixel from a raw local-memory copy, with the software GS's
   swizzle code (vendored, MIT), ps2host::gs::Memory::Address. */
uint32_t Pixel(const uint8_t* vram, uint32_t fbp, uint32_t fbw, uint32_t psm, uint32_t x, uint32_t y) {
    uint32_t nib = 0;
    const uint32_t a = ps2host::gs::Memory::Address(fbp * 32, fbw, x, y, psm, &nib) & 0x3fffff;
    const uint8_t* p = vram + a;
    if (psm == 0x02 || psm == 0x0A) {
        const uint32_t c = uint32_t(p[0]) | uint32_t(p[1]) << 8;
        return ((c & 31) << 3) | (((c >> 5) & 31) << 11) | (((c >> 10) & 31) << 19) | ((c & 0x8000) ? 0x80000000u : 0);
    }
    const uint32_t c = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    return psm == 0x01 ? (c & 0xffffff) | 0x80000000u : c;
}

/* ---------------------------------------------------------------- stream (XSG_GPU_STREAM) */
struct Stream {
    std::string path;
    std::mutex m;
    std::condition_variable cv;
    std::vector<uint8_t> buf, out;
    bool ready = false;
    int fd = -1;
};
Stream* g_stream;

void StreamWriter() {
    Stream& s = *g_stream;
#ifdef _WIN32
    (void)s;   // [debug] stream (a FIFO) is Linux-only; main() never starts this thread on Windows
#else
    for (;;) {
        {
            std::unique_lock<std::mutex> l(s.m);
            s.cv.wait(l, [&] { return s.ready; });
            s.out.swap(s.buf);
            s.ready = false;
        }
        if (s.fd < 0) {
            s.fd = ::open(s.path.c_str(), O_WRONLY | O_NONBLOCK);
            if (s.fd < 0) continue;
            ::fcntl(s.fd, F_SETFL, ::fcntl(s.fd, F_GETFL) & ~O_NONBLOCK);
        }
        size_t off = 0;
        while (off < s.out.size()) {
            ssize_t n = ::write(s.fd, s.out.data() + off, s.out.size() - off);
            if (n <= 0) { ::close(s.fd); s.fd = -1; break; }
            off += size_t(n);
        }
    }
#endif
}

bool StreamWants() {
    if (!g_stream) return false;
    std::lock_guard<std::mutex> l(g_stream->m);
    return !g_stream->ready;
}

/* ---------------------------------------------------------------- window */
#ifdef XSG_GPU_SDL
struct SdlPlatform final : Vulkan::WSIPlatform {
    SDL_Window* win = nullptr;
    bool is_alive = true;
    bool fullscreen = false;
    bool minimized = false;   // no presents (SDL_EVENT_WINDOW_MINIMIZED .. RESTORED)
    bool hdr_changed = true;  // the screen's HDR state is to be read again (and at the start)
    uint32_t w = 1024, h = 896;

    VkSurfaceKHR create_surface(VkInstance instance, VkPhysicalDevice) override {
        VkSurfaceKHR s = VK_NULL_HANDLE;
        if (!SDL_Vulkan_CreateSurface(win, instance, nullptr, &s)) {
            Log("SDL_Vulkan_CreateSurface: %s", SDL_GetError());
            return VK_NULL_HANDLE;
        }
        return s;
    }
    void destroy_surface(VkInstance instance, VkSurfaceKHR surface) override {
        SDL_Vulkan_DestroySurface(instance, surface, nullptr);
    }
    std::vector<const char*> get_instance_extensions() override {
        Uint32 n = 0;
        const char* const* e = SDL_Vulkan_GetInstanceExtensions(&n);
        return e ? std::vector<const char*>(e, e + n) : std::vector<const char*>{};
    }
    uint32_t get_surface_width() override { return w; }
    uint32_t get_surface_height() override { return h; }
    bool alive(Vulkan::WSI&) override { return is_alive; }
    void poll_input() override {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat &&
                (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT)))) {
                fullscreen = !(SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN);   // the window's own state: the system may have set it
                SDL_SetWindowFullscreen(win, fullscreen);
                xsgcfg::Set("display.fullscreen", fullscreen ? "1" : "0");
                continue;
            }
            if (e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED) xsgmonitor::Moved(win);
            if (e.type == SDL_EVENT_DISPLAY_ADDED || e.type == SDL_EVENT_DISPLAY_REMOVED) xsgmonitor::Place(win);   // the one chosen came back
            if (xsgmenu::Event(e)) continue;   // F1 / Esc / F10, and everything while the menu is open
            if (xsginput::Event(e)) continue;
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) is_alive = false;
            if (e.type == SDL_EVENT_WINDOW_MINIMIZED) minimized = true;
#ifdef __APPLE__   // the green button and Control + Command + F are the system's: the setting follows them
            if ((e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) &&
                fullscreen != (e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN)) {
                fullscreen = !fullscreen;
                xsgcfg::Set("display.fullscreen", fullscreen ? "1" : "0");
            }
#endif
            if (e.type == SDL_EVENT_WINDOW_HDR_STATE_CHANGED || e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED) hdr_changed = true;
            if (e.type == SDL_EVENT_WINDOW_RESTORED || e.type == SDL_EVENT_WINDOW_MAXIMIZED || e.type == SDL_EVENT_WINDOW_SHOWN) {
                if (minimized) resize = true;   // a fresh swapchain for the restored window
                minimized = false;
            }
            if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
                w = uint32_t(e.window.data1 > 0 ? e.window.data1 : 1);
                h = uint32_t(e.window.data2 > 0 ? e.window.data2 : 1);
                resize = true;
            }
        }
    }
    void poll_input_async(Granite::InputTrackerHandler*) override { poll_input(); }
};
#endif

/* The Vulkan pipeline cache, kept across runs in $XDG_CACHE_HOME/xsg (~/.cache/xsg): a pipeline's
   first use compiled synchronously (a 30+ ms hitch at an effect's first appearance, every run).
   xsg-gpu is usually ended by a signal, so it is saved whenever it grew (every 10 s, Renderer::After). */
std::string PipelineCachePath(const std::string& name) {
#ifdef _WIN32
    // %LOCALAPPDATA%\xsg\cache
    std::string dir = XsgWinDir("LOCALAPPDATA");
    if (dir.empty()) return dir;
    dir += "/xsg";
    mkdir(dir.c_str(), 0755);
    dir += "/cache";
#else
    const char* x = std::getenv("XDG_CACHE_HOME");
    const char* home = std::getenv("HOME");
    std::string dir = x && *x ? std::string(x) + "/xsg" : home ? std::string(home) + "/.cache/xsg" : std::string();
    if (dir.empty()) return dir;
#endif
    mkdir(dir.c_str(), 0755);
    return dir + name;
}
bool g_pcache;   // the device's cache is initialised (Granite does it only with a filesystem attached)
std::string g_pcache_path;   // a file per kind of GPU: a cache is only good for the one that wrote it
void PipelineCacheLoad(Vulkan::Device& dev) {
    char name[64];   // (another number when many shaders change: old pipelines stay in it)
    const VkPhysicalDeviceProperties& props = dev.get_gpu_properties();
    std::snprintf(name, sizeof name, "/pipelines2-%04x-%04x.bin", props.vendorID, props.deviceID);
    const std::string& path = g_pcache_path = PipelineCachePath(name);
    FILE* f = path.empty() ? nullptr : std::fopen(path.c_str(), "rb");
    if (!f) {
        if (!path.empty()) std::remove(PipelineCachePath("/pipeline_cache.bin").c_str());   // before 2026-12: 28 MB, and some 70 MB of the driver's memory
        g_pcache = dev.init_pipeline_cache(nullptr, 0);
        return;
    }
    std::vector<uint8_t> data;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n > 0) {
        data.resize(size_t(n));
        if (std::fread(data.data(), 1, data.size(), f) != data.size()) data.clear();
    }
    std::fclose(f);
    g_pcache = dev.init_pipeline_cache(data.data(), data.size());   // a stale or corrupt file starts fresh
    if (g_pcache) Log("pipeline cache: %zu KB from %s", data.size() >> 10, path.c_str());
}
void PipelineCacheWrite(const std::vector<uint8_t>& data, size_t n);
/* The cache as it is now, unless it is what was saved last: read on the saving thread, never the
   renderer's.  The read gives nothing while a pipeline is being compiled (a Granite patch,
   port/gpu/CMakeLists.txt: Intel's driver crashed reading a cache that a compile was adding to),
   and paraLLEl-GS compiles on threads of its own, so it tries again until one ends or `until`. */
std::atomic<size_t> g_pcache_saved{0};
bool PipelineCacheRead(Vulkan::Device& dev, std::vector<uint8_t>& data, size_t& n,
                       std::chrono::steady_clock::time_point until) {
    for (;;) {
        n = dev.get_pipeline_cache_size();
        if (n && n == g_pcache_saved) return false;
        // (VK_INCOMPLETE when it grew between the size and the copy: the next try has the new size)
        if (n) {
            data.resize(n);
            if (dev.get_pipeline_cache_data(data.data(), n)) return true;
        }
        if (std::chrono::steady_clock::now() > until) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}
/* At the 10-second tick, on a thread of its own.  last: xsg-gpu ends (Renderer::SaveAndEnd), and
   _Exit follows: wait (at most 1.5 s, so that a quit never seems to hang) for a
   save still being made and for the pipelines being compiled, then write here, so that a run that
   compiled until its end keeps its cache too.  (The device outlives the thread: xsg-gpu ends only by _Exit or a signal.) */
void PipelineCacheSave(Vulkan::Device& dev, bool last = false) {
    static std::atomic<bool> busy{false};
    if (!g_pcache) return;
    if (last) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
        while (busy && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        std::vector<uint8_t> data;
        size_t n;
        if (PipelineCacheRead(dev, data, n, until)) PipelineCacheWrite(data, n);
        return;
    }
    if (busy.exchange(true)) return;   // the last save is still being made
    std::thread([&dev] {
        std::vector<uint8_t> data;
        size_t n;
        if (PipelineCacheRead(dev, data, n, std::chrono::steady_clock::now() + std::chrono::seconds(5))) {
            PipelineCacheWrite(data, n);
            g_pcache_saved = n;
        }
        busy = false;
    }).detach();
}
void PipelineCacheWrite(const std::vector<uint8_t>& data, size_t n) {
    const std::string& path = g_pcache_path;
    if (path.empty()) return;
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return;
    const bool ok = std::fwrite(data.data(), 1, n, f) == n;
    if (std::fclose(f) != 0 || !ok) return;
    // (Windows: xsg_win_compat.h's xsg_w32_rename, which replaces the old file, as rename() there does not
    // (issue #3: every start compiled again), and tries again while a virus scanner holds it)
    std::rename(tmp.c_str(), path.c_str());
}

struct Renderer {
    std::unique_ptr<Vulkan::Context> ctx;
    std::unique_ptr<Vulkan::Device> headless_dev;
#ifdef XSG_GPU_SDL
    std::unique_ptr<SdlPlatform> platform;
    std::unique_ptr<Vulkan::WSI> wsi;
#endif
    Vulkan::Device* dev = nullptr;
    GSInterface gs;
    bool windowed = false;
    uint64_t vsyncs = 0, gif_bytes = 0, presents = 0, engine_presents = 0;
    uint64_t gs_changes = 0;   // messages other than the vsync tick ever (a new image is possible)
    std::string shot_path;                        // the menu's screenshot request
    std::vector<std::string> ui_shots;            // GPU_MSG_UI_SHOT: shots of the finished picture, UI included
    Vulkan::ImageHandle pinned;                   // one's picture at a moment of its own (PATH|t: After)
    uint32_t ui_w = 1920, ui_h = 1080;            // headless: [debug] ui_size
    int window_scale = 2;
    bool pmode_raw = xsgcfg::GetBool("debug.pmode_raw"), pmode_logged = false;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    uint32_t hires = 0;
    int boot_ssaa = 1;   // [renderer] ssaa as the GS was created with
    std::string aspect = "4:3";
    bool integer_scale = false, nearest = false;

    static constexpr Vulkan::ContextCreationFlags kFlags = Vulkan::CONTEXT_CREATION_ENABLE_PUSH_DESCRIPTOR_BIT |
                                                           Vulkan::CONTEXT_CREATION_ENABLE_DESCRIPTOR_HEAP_BIT |
                                                           Vulkan::CONTEXT_CREATION_ENABLE_DESCRIPTOR_BUFFER_BIT;

    bool InitWindow() {
#ifdef XSG_GPU_SDL
#ifdef __APPLE__   // the name in the menu bar ("Quit ..."): xsg-gpu has no Info.plist of its own.  Elsewhere it would rename the window's class.
        SDL_SetAppMetadata("Xenosaga Episode I Redux", nullptr, nullptr);
#endif
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) { Log("SDL_Init: %s", SDL_GetError()); return false; }
        int scale = xsgcfg::GetInt("display.window_scale");
        if (scale < 1) scale = 1;
        window_scale = scale;
        platform = std::make_unique<SdlPlatform>();
        int ww, wh;
        WindowSize(scale, &ww, &wh);
        platform->win = SDL_CreateWindow("Xenosaga Episode I Redux", ww, wh,
                                         SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if (!platform->win) { Log("SDL_CreateWindow: %s", SDL_GetError()); return false; }
#ifdef __APPLE__
        xsgmac::ShowIcon(platform->win);
#endif
        int pw = 0, ph = 0;
        SDL_SetWindowMinimumSize(platform->win, 320, 240);
        xsgmonitor::Refresh();
        if (!xsgmonitor::Place(platform->win)) {   // [display] monitor; else on the display the game was started from: where the pointer is
            float mx = 0, my = 0;
            SDL_GetGlobalMouseState(&mx, &my);
            const SDL_Point at = {int(mx), int(my)};
            if (const SDL_DisplayID d = SDL_GetDisplayForPoint(&at); d && d != SDL_GetDisplayForWindow(platform->win)) {
                SDL_SetWindowPosition(platform->win, int(SDL_WINDOWPOS_CENTERED_DISPLAY(d)), int(SDL_WINDOWPOS_CENTERED_DISPLAY(d)));
                SDL_SyncWindow(platform->win);
            }
        }
        if (xsgcfg::GetBool("display.fullscreen")) {
            platform->fullscreen = true;
            SDL_SetWindowFullscreen(platform->win, true);
            SDL_SyncWindow(platform->win);
        }
        xsgmonitor::Moved(platform->win);
        SDL_GetWindowSizeInPixels(platform->win, &pw, &ph);
        platform->w = uint32_t(pw > 0 ? pw : ww);
        platform->h = uint32_t(ph > 0 ? ph : wh);
        xsg_wsi_async_present = xsgcfg::GetBool("debug.present_thread");
        wsi = std::make_unique<Vulkan::WSI>();
        wsi->set_platform(platform.get());
        wsi->set_backbuffer_format(Vulkan::BackbufferFormat::UNORM);
        // Granite creates the swapchain COLOR_ATTACHMENT only unless told otherwise;
        // the present path clears and blits into it (ico-recomp's WSI usage fix).
        wsi->set_extra_usage_flags(VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        // Present mode.  The renderer thread is the ring consumer, so a blocking
        // present (fifo) paces the whole pipeline to the display; mailbox (the
        // default) never blocks and the game's own vblank timer paces it.
        std::string pm = xsgcfg::Get("display.present");
        wsi->set_present_mode(PresentModeOf(pm));
        SetAcquireTimeout(PresentModeOf(pm));
        ApplyShape();
        Log("window: present %s, aspect %s, %s scaling, %s filter, F11 fullscreen", pm.c_str(), aspect.c_str(),
            integer_scale ? "integer" : "fit", nearest ? "nearest" : "linear");
        bool ok = wsi->init_context_from_platform(eg::ahead::kFirstIndex + eg::ahead::kThreads, {}, kFlags) && wsi->init_device();   // threads: the ownership GS's, frame_rate's, the engine's ahead
        // Three frames between the CPU and the GPU, not Granite's two: begin_frame waits for the
        // older frame's GPU work, which on Windows can sit behind a late compositor (#3).
        if (ok) wsi->get_device().init_frame_contexts(3);
        if (!ok || !wsi->init_surface_swapchain()) {
            Log("WSI init failed");
            wsi.reset();
            SDL_DestroyWindow(platform->win);
            platform.reset();
            return false;
        }
        dev = &wsi->get_device();
        windowed = true;
        return true;
#else
        return false;
#endif
    }

    /* [display] window_scale: the usual window sizes, 16:9 or (with the PS2's picture) 4:3. */
    static void WindowSize(int scale, int* w, int* h) {
        static const int kH[] = {480, 720, 900, 1080, 1440};
        *h = kH[std::clamp(scale, 1, 5) - 1];
        *w = xsgcfg::GetBool("display.widescreen") && !xsgdraw::Gs() ? (*h * 16 + 8) / 9 : *h * 4 / 3;
        *w &= ~1;
    }

    /* FIFO paces to the display by design: wait.  Otherwise at most 3 ms (Present skips). */
    static void SetAcquireTimeout(Vulkan::PresentMode m) {
        xsg_wsi_acquire_timeout_ns = m == Vulkan::PresentMode::SyncToVBlank ? ~0ull : 3000000ull;
    }

    static Vulkan::PresentMode PresentModeOf(const std::string& pm) {
        if (pm == "fifo" || pm == "vsync") return Vulkan::PresentMode::SyncToVBlank;
        if (pm == "immediate") return Vulkan::PresentMode::UnlockedForceTearing;
        if (pm == "auto") return Vulkan::PresentMode::UnlockedMaybeTear;
        return Vulkan::PresentMode::UnlockedNoTearing;
    }

    void ApplyShape() {
        aspect = xsgcfg::Get("display.aspect");
        integer_scale = xsgcfg::Get("display.scale_mode") == "integer";
        nearest = xsgcfg::Get("display.filter") == "nearest";
    }
    /* The in-game menu changed a display.* setting: follow it (between frames). */
    void ApplyVideo() {
        ApplyShape();
#ifdef XSG_GPU_SDL
        if (!windowed) return;
        bool fs = xsgcfg::GetBool("display.fullscreen");
        if (fs != platform->fullscreen) {
            platform->fullscreen = fs;
            SDL_SetWindowFullscreen(platform->win, fs);
        }
        if (xsgmonitor::Changed()) xsgmonitor::Place(platform->win);
        int sc = std::max(1, xsgcfg::GetInt("display.window_scale"));
        if (sc != window_scale) {
            window_scale = sc;
            int ww, wh;
            WindowSize(sc, &ww, &wh);
            if (!fs) SDL_SetWindowSize(platform->win, ww, wh);
        }
        auto mode = PresentModeOf(xsgcfg::Get("display.present"));
        if (mode != wsi->get_present_mode()) {
            Log("present mode -> %s (swapchain recreated)", xsgcfg::Get("display.present").c_str());
            wsi->set_present_mode(mode);
            SetAcquireTimeout(mode);
        }
        ApplyHdr();
#endif
    }

    /* [display] hdr: what the screen says, and the swapchain's format by it (engine/eg_hdr.h); the first one it takes.  Between frames. */
    void ApplyHdr() {
#ifdef XSG_GPU_SDL
        if (!windowed) return;
        const SDL_PropertiesID p = SDL_GetWindowProperties(platform->win);
        eg::hdr::SetScreen(SDL_GetBooleanProperty(p, SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false), SDL_GetFloatProperty(p, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, 1.0f),
                           SDL_GetFloatProperty(p, SDL_PROP_WINDOW_HDR_HEADROOM_FLOAT, 1.0f));
        for (const Vulkan::BackbufferFormat f : eg::hdr::Formats()) {
            if (f != wsi->get_backbuffer_format()) wsi->set_backbuffer_format(f);
            const VkColorSpaceKHR cs = wsi->get_backbuffer_color_space();
            if (f == Vulkan::BackbufferFormat::UNORM || cs == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT || cs == VK_COLOR_SPACE_HDR10_ST2084_EXT) break;
        }
        eg::hdr::Took(wsi->get_backbuffer_color_space());
        if (eg::hdr::On() == eg::hdr::Kind::kHdr10) wsi->set_hdr_metadata(eg::hdr::Metadata());
#endif
    }

    const char* PresentName() const {
#ifdef XSG_GPU_SDL
        if (windowed) {
            switch (wsi->get_present_mode()) {
            case Vulkan::PresentMode::SyncToVBlank: return "FIFO (vsync)";
            case Vulkan::PresentMode::UnlockedForceTearing: return "Immediate";
            case Vulkan::PresentMode::UnlockedMaybeTear: return "Auto";
            default: return "Mailbox";
            }
        }
#endif
        return "headless";
    }

    bool InitHeadless() {
        ctx = std::make_unique<Vulkan::Context>();
        ctx->set_num_thread_indices(eg::ahead::kFirstIndex + eg::ahead::kThreads);   // the renderer, the ownership GS, frame_rate's and the engine's ahead
        if (!ctx->init_instance_and_device(nullptr, 0, nullptr, 0, kFlags)) return false;
        headless_dev = std::make_unique<Vulkan::Device>();
        headless_dev->set_context(*ctx);
        headless_dev->init_frame_contexts(4);
        dev = headless_dev.get();
        return true;
    }

    bool Init() {
        if (const char* mb = xsgcfg::CStr("debug.card_mb")) setenv("XSG_CARD_MB", mb, 1);   // (a small card, tests: CMakeLists.txt)
        if (xsgcfg::GetBool("debug.card_log")) setenv("XSG_MEM_LOG", "1", 1);
        if (!xsgcfg::GetBool("debug.vulkan_validation")) setenv("GRANITE_VULKAN_NO_VALIDATION", "1", 0);
        else {   // a Release Granite has no validation code of its own: the loader's switch, with synchronization checks
            setenv("VK_INSTANCE_LAYERS", "VK_LAYER_KHRONOS_validation", 0);
            setenv("VK_KHRONOS_VALIDATION_VALIDATE_SYNC", "true", 0);
        }
        xsgprof::Init();
        xsgprof::Mem("process start");
#ifdef __APPLE__
        xsgmac::UseBundledVulkan();
#endif
        if (!Vulkan::Context::init_loader(nullptr)) {
            Log("no Vulkan loader");
            g_why = N_("No Vulkan driver was found on this computer, and the game draws with Vulkan. Install the newest driver "
                       "for your graphics card, then start the game again.");
            return false;
        }
        if (!xsgcfg::GetBool("debug.headless") && !InitWindow()) Log("no window; running headless");
        bool sdl_input = windowed;
#ifdef XSG_GPU_SDL
        // Headless: input only for the synthetic test hook (no real devices).
        if (!windowed && xsgcfg::CStr("debug.input_test") && *xsgcfg::CStr("debug.input_test"))
            sdl_input = SDL_Init(SDL_INIT_EVENTS);
#endif
        xsginput::Init(reinterpret_cast<GpuPad*>(reinterpret_cast<uint8_t*>(shm) + XSG_GPU_PAD_OFF),
                       &reinterpret_cast<HudShared*>(reinterpret_cast<uint8_t*>(shm) + XSG_GPU_HUD_OFF)->back, sdl_input);
        if (!dev && !InitHeadless()) {
            Log("no Vulkan device");
            g_why = N_("No graphics card on this computer could be used with Vulkan: the driver is missing or too old, or the "
                       "card is. Install the newest driver for your graphics card, then start the game again.");
            return false;
        }
        xsgprof::Mem("the Vulkan device");
        PipelineCacheLoad(*dev);
        xsgprof::Mem("the pipeline cache");
        GSOptions o = {};
        // not dynamic: a rate that can change live keeps 16 sample planes of GS memory and their upkeep
        // (150 MB), and the menu offers no live change of ssaa
        o.dynamic_super_sampling = false;
        int ss = xsgcfg::CStr("renderer.ssaa") ? std::atoi(xsgcfg::CStr("renderer.ssaa")) : 1;
        switch (ss) {
        case 2: o.super_sampling = SuperSampling::X2; break;
        case 4: o.super_sampling = SuperSampling::X4; break;
        case 8: o.super_sampling = SuperSampling::X8; break;
        case 16: o.super_sampling = SuperSampling::X16; break;
        default: ss = 1; o.super_sampling = SuperSampling::X1; break;
        }
        o.super_sampled_textures = ss > 1 && xsgcfg::GetBool("renderer.ssaa_textures");
        boot_ssaa = ss;
        hires = ss >= 4 && xsgcfg::GetBool("renderer.hires_scanout");
        gs_options = o;
        if (const char* z = xsgcfg::CStr("debug.ui_size"); z && *z) {
            unsigned zw = 0, zh = 0;
            if (std::sscanf(z, "%ux%u", &zw, &zh) == 2 && zw >= 320 && zh >= 240 && zw <= 7680 && zh <= 4320) ui_w = zw, ui_h = zh;
        }
        eg::card::Check(*dev);
        if (shm->engine_off) eg::card::Stopped();
        if (eg::card::Why() && xsgdraw::Engine()) xsgcfg::Set("renderer.engine", "ps2");   // (the game hears of it as of the menu)
        if (xsgcfg::FirstStart() && !xsgdeck::IsDeck()) {   // a new player's preset goes by the card (the Deck's: xsgdeck::Start)
            pcui::ApplyLook(eg::card::Look());
            xsgcfg::SaveNow();
            Log("first start: the \"%s\" graphics preset for this card", eg::card::Look());
        } else if (pcui::FillLook()) {
            xsgcfg::SaveNow();
            Log("the Redux preset: what is new in it since this file was written is on");
        }
        eg::Init(dev, shm);
        if (!eg::Alone() && !StartGs()) {
            g_why = N_("The graphics card's driver could not start the game's renderer. Install the newest driver for your "
                       "graphics card, then start the game again.");
            return false;
        }
        if (xsgprof::g_on) {   // paraLLEl-GS's own GPU timestamps, logged every 600 vsyncs (gpu_prof)
            DebugMode dm = {};
            dm.timestamps = true;
            gs_debug = dm, gs_debug_mode = true;
            if (gs_on) gs.set_debug_mode(dm);
        }
        InitMenu();
        InitCrt();
        eg::warm::Start(*dev, eg::On(), gs_on);
        xsgglyph::Init();
        xsgui::HudInit(shm);
        xsgui::PointerInit(shm);
        pcui::Init(shm);
        xsgprof::Mem("the UI");
        const auto& p = dev->get_gpu_properties();
        Log("paraLLEl-GS on \"%s\" (Vulkan %u.%u), %s, SSAA %dx%s%s", p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion),
            VK_API_VERSION_MINOR(p.apiVersion), windowed ? "windowed" : "headless", ss,
            o.super_sampled_textures ? " +textures" : "", hires ? " +hires scanout" : "");
        return true;
    }

    /* The GS's emulation takes 150 MB of memory and more on the card: it is there from when somebody needs it (eg::Alone: nobody does). */
    GSOptions gs_options = {};
    bool gs_on = false, stood_still = false;
    bool StartGs() {
        if (gs_on) return true;
        const PrivRegisterState was = gs.get_priv_register_state();
        if (!gs.init(dev, gs_options)) { Log("GSInterface::init failed"); return false; }
        const_cast<PrivRegisterState&>(gs.get_priv_register_state()) = was;
        if (gs_debug_mode) gs.set_debug_mode(gs_debug);
        xsgprof::Mem("the GS");
        xsgglyph::SetGs(&gs);       // (glyph_log reads its memory: not before it is there)
        return gs_on = true;
    }
    DebugMode gs_debug = {};
    bool gs_debug_mode = false;

    void Priv(uint32_t off, uint64_t v) {
        auto& priv = const_cast<PrivRegisterState&>(gs.get_priv_register_state());
        off &= 0x1ff0;
        eg::Priv(off, v);
        // PMODE as the software GS and the screenshots read it (gs_bridge.cpp):
        // circuit 1 (or 2 when only EN2 is set), opaque.  The game's PMODE
        // (from the libgraph stubs in sdk.c, e.g. 0x8004: EN1/EN2 off, MMOD 0)
        // made paraLLEl-GS scan out black or near-black.  [debug] pmode_raw = 1
        // passes the register through as written.
        if (off == 0 && !pmode_raw && !((v & 3) == 2)) {
            const uint64_t nv = (v & ~uint64_t(0xffe3)) | 1 | 0x20 | 0xff00;   // EN1, MMOD (use ALP), ALP 0xff
            if (!pmode_logged && nv != v) {
                Log("PMODE 0x%llx -> 0x%llx (circuit 1 opaque, as the software GS shows it)", (unsigned long long)v, (unsigned long long)nv);
                pmode_logged = true;
            }
            v = nv;
        }
        if (off < 0x1000) priv.qwords_lo[(off >> 4) * 2] = v;
        else priv.qwords_hi[((off - 0x1000) >> 4) * 2] = v;
    }

    /* Destination size in a bw x bh backbuffer: the display aspect (4:3 unless
       "stretch"), and with integer scaling the largest whole multiple of the
       scanout height that fits (fit scaling if even 1x does not). */
    /* [display] widescreen (the new engine): the picture is as wide as the window's
       shape asks for (xsgshape::WideW() x 448 at the 4:3 display's pixel aspect), never stretched. */
    static constexpr int kNarrowW = 512;
    static bool Widescreen() { return eg::On() && xsgcfg::GetBool("display.widescreen"); }
    void Fit(int bw, int bh, int src_h, int* dw, int* dh) const {
        int an = 4, ad = 3;
        if (Widescreen()) { an = 4 * xsgshape::WideW(); ad = 3 * kNarrowW; }
        else if (aspect == "stretch") { *dw = bw; *dh = bh; return; }
        else if (aspect == "16:9") { an = 16; ad = 9; }
        int h = bh, w = bh * an / ad;
        if (w > bw) { w = bw; h = bw * ad / an; }
        if (integer_scale && src_h > 0) {
            int k = h / src_h;
            if (k >= 1) { h = k * src_h; w = h * an / ad; }
        } else if (bw - w <= bw / 100 && bh - h <= bh / 100) {   // all but the window's shape: no hairline bars
            w = bw;
            h = bh;
        }
        *dw = w;
        *dh = h;
    }

    void InitMenu();

    /* The game image a present shows: the new engine's picture when there is one, else the scanout. */
    /* Widescreen: *wide is set when the image has the side bands; without them it is the 4:3 frame, shown pillarboxed. */
    const Vulkan::Image* Source(const ScanoutResult& so, int* sx0, int* sy0, int* sw, int* sh, int* src_h,
                                bool* wide = nullptr) {
        if (wide) *wide = false;
        const Vulkan::Image* src = so.image.get();
        *sx0 = 0;
        *sy0 = 0;
        *sw = src ? int(src->get_width()) : 0;
        *sh = src ? int(src->get_height()) : 0;
        *src_h = *sh;
        if (const Vulkan::Image* own = pinned ? pinned.get() : eg::Picture().get()) {     // the new renderer's: nothing of the others' beside it
            *sw = int(own->get_width()), *sh = int(own->get_height()), *src_h = eg::picture::Exact() ? 448 : 0;   // (integer scaling: of the PS2's lines only)
            if (wide) *wide = xsgshape::WideW() > kNarrowW && !eg::Narrow(*own);
            return own;
        }
        return src;
    }

    /* Clear bb (TRANSFER_DST) and blit the game image into it, fitted. */
    /* CRT filter ([display] crt): the game image goes to crt_src (sampled) instead of
       the target, and DrawCrt draws it into the target's render pass. */
    Vulkan::Program* crt_prog = nullptr;
    Vulkan::ImageHandle crt_src;
    int crt_rect[4] = {0, 0, 0, 0}, crt_lines[2] = {448, 512};
    struct CrtParams { float scan, mask, halation, bloom, curvature, blur; int masktype; };
    bool CrtOn() const { return crt_prog && xsgcfg::Get("display.crt") != "off" && !xsgcfg::Get("display.crt").empty(); }
    CrtParams CrtStyle() {
        const std::string m = xsgcfg::Get("display.crt");
        CrtParams c = {0.55f, 0.0f, 0.0f, 0.10f, 0.0f, 0.35f, 0};   // scanlines
        if (m == "consumer") c = {0.35f, 0.40f, 0.25f, 0.25f, 0.06f, 1.10f, 2};
        else if (m == "trinitron") c = {0.50f, 0.40f, 0.15f, 0.15f, 0.03f, 0.60f, 1};
        else if (m == "pvm") c = {0.75f, 0.30f, 0.05f, 0.05f, 0.00f, 0.30f, 4};
        else if (m == "shadow") c = {0.40f, 0.50f, 0.20f, 0.20f, 0.08f, 0.80f, 3};
        auto ovr = [](const char* key, float& v, float scale) {
            const int x = xsgcfg::GetInt(key);
            if (x >= 0) v = float(x) * scale;
        };
        ovr("display.crt_scanlines", c.scan, 0.01f);
        ovr("display.crt_mask", c.mask, 0.01f);
        ovr("display.crt_halation", c.halation, 0.01f);
        ovr("display.crt_bloom", c.bloom, 0.01f);
        ovr("display.crt_curvature", c.curvature, 0.0025f);   // 0..100 -> 0..0.25
        return c;
    }
    void InitCrt() {
        Vulkan::ResourceLayout vl, fl;
        fl.output_mask = 1;
        fl.sets[0].sampled_image_mask = 1;
        fl.sets[0].meta[0].array_size = 1;
        fl.push_constant_size = 52;
        vl.push_constant_size = 52;
        crt_prog = dev->request_program(dev->request_shader(kCrtVert, sizeof kCrtVert, &vl),
                                        dev->request_shader(kCrtFrag, sizeof kCrtFrag, &fl));
    }
    void DrawCrt(Vulkan::CommandBuffer& cmd) {
        if (!crt_src) return;
        const CrtParams c = CrtStyle();
        cmd.set_opaque_state();
        cmd.set_program(crt_prog);
        cmd.set_depth_test(false, false);
        cmd.set_cull_mode(VK_CULL_MODE_NONE);
        cmd.set_primitive_topology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
        VkViewport vp = {float(crt_rect[0]), float(crt_rect[1]), float(crt_rect[2]), float(crt_rect[3]), 0, 1};
        cmd.set_viewport(vp);
        cmd.set_texture(0, 0, crt_src->get_view(), Vulkan::StockSampler::LinearClamp);
        struct { float lines[2], outsz[2], scan, mask, halation, bloom, curvature, blur, strength; int32_t masktype, interlace; } pc = {
            {float(crt_lines[0]), float(crt_lines[1])}, {float(crt_rect[2]), float(crt_rect[3])}, c.scan, c.mask, c.halation,
            c.bloom, c.curvature, c.blur, std::max(0, std::min(100, xsgcfg::GetInt("display.crt_strength"))) * 0.01f,
            c.masktype, xsgcfg::GetBool("display.crt_interlace") ? 1 : 0};
        static_assert(sizeof pc == 52, "crt push constants");
        cmd.push_constants(&pc, 0, sizeof pc);
        cmd.draw(3);
    }


    /* A picture to blit to and from, filled from part of another. */
    Vulkan::ImageHandle Scaled(Vulkan::CommandBuffer& cmd, const Vulkan::Image& src, int sx, int sy, int sw, int sh, int w, int h) {
        auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(uint32_t(w), uint32_t(h), VK_FORMAT_R8G8B8A8_UNORM);
        ci.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
        ci.layout = Vulkan::ImageLayout::General;
        auto img = dev->create_image(ci);
        cmd.image_barrier(*img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                          VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        cmd.blit_image(*img, src, {0, 0, 0}, {w, h, 1}, {sx, sy, 0}, {sw, sh, 1}, 0, 0, 0, 0, 1, VK_FILTER_LINEAR);
        cmd.barrier(VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
        return img;
    }
    /* A source larger than the target (the engine's picture at 4-8x in a window) is
       brought down by 2x linear halvings, each a 2x2 box filter, until it is within
       2x of the target.  One nearest (or even linear) blit from 4x+ skips most source
       pixels: jagged edges and lost detail.  "nearest" applies to upscaling only.
       Returns the last one (kept alive by `chain`) and its rectangle. */
    const Vulkan::Image* Halve(Vulkan::CommandBuffer& cmd, const Vulkan::Image* src, int* sx, int* sy, int* sw, int* sh, int dw,
                               int dh, std::vector<Vulkan::ImageHandle>& chain) {
        while (*sw >= 2 * dw && *sh >= 2 * dh) {
            chain.push_back(Scaled(cmd, *src, *sx, *sy, *sw, *sh, *sw / 2, *sh / 2));
            src = chain.back().get();
            *sx = *sy = 0;
            *sw /= 2;
            *sh /= 2;
        }
        return src;
    }

    /* What a native menu is drawn over (pcui/): the game's picture as it was when the menu opened, blurred
       by going down to a few dozen pixels and back up in linear steps.  Kept as a small image and stretched
       over the whole window, so an open menu costs no more than this one blit. */
    Vulkan::ImageHandle backdrop;
    ScanoutResult last_so;                        // the last vsync's (thumbnails and backdrops are taken between vsyncs)
    void TakeBackdrop() {
        int sx, sy, sw, sh, src_h;
        bool wide = false;
        const Vulkan::Image* src = Source(last_so, &sx, &sy, &sw, &sh, &src_h, &wide);
        if (!src || !sw || !sh) return;
        if (gs_on) gs.flush();
        StillMiddle(*src, &sx, sy, &sw, sh, &wide, true);
        auto cmd = dev->request_command_buffer();
        std::vector<Vulkan::ImageHandle> chain;
        const int w = 64, h = std::max(8, 64 * sh * 3 / (sw * 4) * 4 / 3);
        src = Halve(*cmd, src, &sx, &sy, &sw, &sh, w, h, chain);
        chain.push_back(Scaled(*cmd, *src, sx, sy, sw, sh, w, h));
        for (int k = 2; k <= 8; k *= 2) chain.push_back(Scaled(*cmd, *chain.back(), 0, 0, w * k / 2, h * k / 2, w * k, h * k));
        backdrop = chain.back();
        dev->submit(cmd);
    }
    /* A picture black beside 4:3 (a still in the frame alone, still_sides.h): its middle, which is the 4:3 frame's picture.  Read back
       (look) for a menu's backdrop and a thumbnail somebody waits for; the ones taken under a menu that wait for nothing go by that answer. */
    bool backdrop_still = false;
    void StillMiddle(const Vulkan::Image& src, int* sx, int sy, int* sw, int sh, bool* wide, bool look) {
        const int mid = *sw * kNarrowW / xsgshape::WideW();
        if (look) backdrop_still = *wide && Widescreen() && xsgstill::BareSides(*dev, src, *sx, sy, *sw, sh, mid);
        if (!*wide || !backdrop_still || !(look || pcui::Active() || xsgui::HudBackdrop())) return;
        *sx += (*sw - mid) / 2, *sw = mid, *wide = false;
    }
    /* Over the whole target, cropped to its shape; the picture's own proportions are the display's. */
    void BlitBackdrop(Vulkan::CommandBuffer& cmd, const Vulkan::Image& bb) { BlitBackdrop(cmd, bb, backdrop.get()); }
    void BlitBackdrop(Vulkan::CommandBuffer& cmd, const Vulkan::Image& bb, const Vulkan::Image* backdrop) {
        VkClearValue clear = {};
        cmd.clear_image(bb, clear);
        if (!backdrop) return;
        cmd.barrier(VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_BLIT_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT);
        const int bw = int(bb.get_width()), bh = int(bb.get_height()), iw = int(backdrop->get_width()), ih = int(backdrop->get_height());
        int dw, dh;
        Fit(1 << 14, bh, 0, &dw, &dh);            // the picture's shape on this display, at the target's height
        if (aspect == "stretch" && !Widescreen()) dw = bw;
        int cw = iw, ch = ih;                      // the part of it that covers the target
        if (dw < bw) ch = std::max(1, int(int64_t(ih) * dw / bw));
        else cw = std::max(1, int(int64_t(iw) * bw / dw));
        cmd.blit_image(bb, *backdrop, {0, 0, 0}, {bw, bh, 1}, {(iw - cw) / 2, (ih - ch) / 2, 0}, {cw, ch, 1}, 0, 0, 0, 0, 1,
                       VK_FILTER_LINEAR);
    }

    /* GPU_MSG_THUMB: the picture without UI as w x h RGB, cropped to that shape.  later: the message's seq when nobody
       waits for it; the GPU's copy is then picked up at a vsync that finds it done. */
    struct { Vulkan::BufferHandle buf; Vulkan::Fence fence; uint32_t w = 0, h = 0, seq = 0; } late_thumb;
    GpuPic* Pic() { return reinterpret_cast<GpuPic*>(reinterpret_cast<uint8_t*>(shm) + XSG_GPU_PIC_OFF); }
    void ThumbCopy(const Vulkan::Buffer& buf, uint32_t w, uint32_t h, uint8_t* rgb) {
        const uint8_t* px = static_cast<const uint8_t*>(dev->map_host_buffer(buf, Vulkan::MEMORY_ACCESS_READ_BIT));
        for (size_t i = 0; i < size_t(w) * h; ++i) std::memcpy(rgb + i * 3, px + i * 4, 3);
        dev->unmap_host_buffer(buf, Vulkan::MEMORY_ACCESS_READ_BIT);
    }
    void ThumbPoll() {
        if (!late_thumb.buf || !late_thumb.fence->wait_timeout(0)) return;
        ThumbCopy(*late_thumb.buf, late_thumb.w, late_thumb.h, Pic()->rgb);
        Pic()->w = late_thumb.w;
        Pic()->h = late_thumb.h;
        __atomic_store_n(&Pic()->seq, late_thumb.seq, __ATOMIC_RELEASE);
        late_thumb = {};
    }
    void Thumb(uint32_t w, uint32_t h, uint32_t later = 0) {
        if (later) {
            late_thumb = {};
            Pic()->w = Pic()->h = 0;
            if (size_t(w) * h * 3 > XSG_GPU_PIC_MAX) return;
        } else {
            std::memset(reply, 0, size_t(w) * h * 3);
        }
        int sx, sy, sw, sh, src_h;
        bool wide = false;
        const Vulkan::Image* src = Source(last_so, &sx, &sy, &sw, &sh, &src_h, &wide);
        if (!src || !sw || !sh) {
            if (later) __atomic_store_n(&Pic()->seq, later, __ATOMIC_RELEASE);
            return;
        }
        if (gs_on) gs.flush();
        StillMiddle(*src, &sx, sy, &sw, sh, &wide, !later);
        int dw, dh;
        Fit(1 << 14, int(h), 0, &dw, &dh);
        if (aspect == "stretch" && !Widescreen()) dw = int(h) * 4 / 3;
        const bool still = Widescreen() && !wide;      // the 4:3 frame alone: undistorted, its blur beside it
        if (!still && dw < int(w)) { const int keep = std::max(1, int(int64_t(sh) * dw / int(w))); sy += (sh - keep) / 2; sh = keep; }
        else if (!still) { const int keep = std::max(1, int(int64_t(sw) * int(w) / dw)); sx += (sw - keep) / 2; sw = keep; }
        Vulkan::BufferCreateInfo bi = {};
        bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        bi.domain = Vulkan::BufferDomain::CachedHost;
        bi.size = VkDeviceSize(w) * h * 4;
        auto buf = dev->create_buffer(bi);
        auto cmd = dev->request_command_buffer();
        std::vector<Vulkan::ImageHandle> chain;
        Vulkan::ImageHandle img;
        if (still) img = xsgstill::Thumb(*dev, *cmd, *src, sx, sy, sw, sh, int(w), int(h), dw, FrameW(*src, dw), chain);
        else src = Halve(*cmd, src, &sx, &sy, &sw, &sh, int(w), int(h), chain), img = Scaled(*cmd, *src, sx, sy, sw, sh, int(w), int(h));
        cmd->copy_image_to_buffer(*buf, *img, 0, {}, {w, h, 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
        cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
        Vulkan::Fence fence;
        dev->submit(cmd, &fence);
        if (later) {
            late_thumb.buf = buf, late_thumb.fence = fence;
            late_thumb.w = w, late_thumb.h = h, late_thumb.seq = later;
            return;
        }
        fence->wait();
        ThumbCopy(*buf, w, h, reply);
    }

    void BlitGame(Vulkan::CommandBuffer& cmd, const Vulkan::Image& bb, const ScanoutResult& so, bool fit, bool* engine,
                  bool crt = false) {
        int sx0, sy0, sw, sh, src_h;
        bool wide = false;
        const Vulkan::Image* src = Source(so, &sx0, &sy0, &sw, &sh, &src_h, &wide);
        if (engine) *engine = src && src != so.image.get();
        if (src) last_image_w = uint32_t(sw), last_image_h = uint32_t(sh);
        BlitPicture(cmd, bb, src, sx0, sy0, sw, sh, src_h, wide, fit, crt, game_rect);
    }
    /* How much of a picture dw wide when fitted one without the side bands takes: the 4:3 frame, or a cutscene drawn narrower
       ([display] cutscene_shape) its own width; shape: that cutscene's, 0 none */
    static int FrameW(const Vulkan::Image& src, int dw, uint32_t* shape = nullptr) {
        return dw * std::max(int(eg::NarrowWide(src, shape)), kNarrowW) / xsgshape::WideW();
    }
    /* The part of `src` at sx0, sy0 onto bb; rect: where the GS frame's part of it went. */
    void BlitPicture(Vulkan::CommandBuffer& cmd, const Vulkan::Image& bb, const Vulkan::Image* src, int sx0, int sy0, int sw, int sh,
                     int src_h, bool wide, bool fit, bool crt, float rect[4]) {
        VkClearValue clear = {};
        cmd.clear_image(bb, clear);
        if (!src) return;
        int dw = int(bb.get_width()), dh = int(bb.get_height());
        if (fit) Fit(int(bb.get_width()), int(bb.get_height()), src_h, &dw, &dh);
        int x0 = (int(bb.get_width()) - dw) / 2;
        const int y0 = (int(bb.get_height()) - dh) / 2;
        // Widescreen: the 16:9 picture's centre 4:3 is the GS frame (and the UI's game area);
        // a frame without side bands is pillarboxed into it.
        const bool ws = fit && Widescreen();
        const int cw = ws ? dw * kNarrowW / xsgshape::WideW() : dw, cx0 = x0 + (dw - cw) / 2;
        uint32_t shape = 0;
        if (ws && !wide) {
            const int fw = FrameW(*src, dw, &shape);
            x0 += (dw - fw) / 2, dw = fw;
        }
        if (fit) xsgshape::Shown(pcui::Active() ? 0 : int(shape));     // the HUD within a cutscene's shape; a menu over it as wide as ever
        cmd.barrier(VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_BLIT_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT);
        rect[0] = float(cx0); rect[1] = float(y0); rect[2] = float(cw); rect[3] = float(dh);
        const int from_w = sw, from_h = sh;
        static std::vector<Vulkan::ImageHandle> chain;
        chain.clear();
        src = Halve(cmd, src, &sx0, &sy0, &sw, &sh, dw, dh, chain);
        const bool down = sw > dw || sh > dh;
        if (crt) {
            // the (downsampled) game image into a sampled image for DrawCrt
            if (!crt_src || int(crt_src->get_width()) != sw || int(crt_src->get_height()) != sh) {
                auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(uint32_t(sw), uint32_t(sh), VK_FORMAT_R8G8B8A8_UNORM);
                ci.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
                ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
                ci.layout = Vulkan::ImageLayout::General;
                crt_src = dev->create_image(ci);
                cmd.image_barrier(*crt_src, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                                  VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            } else {
                cmd.barrier(VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                            VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            }
            cmd.blit_image(*crt_src, *src, {0, 0, 0}, {sw, sh, 1}, {sx0, sy0, 0}, {sw, sh, 1}, 0, 0, 0, 0, 1,
                           VK_FILTER_NEAREST);
            cmd.barrier(VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            crt_rect[0] = x0;
            crt_rect[1] = y0;
            crt_rect[2] = dw;
            crt_rect[3] = dh;
            crt_lines[0] = src_h;
            crt_lines[1] = std::max(1, int(int64_t(src_h) * from_w / std::max(1, from_h)));
            return;
        }
        cmd.blit_image(bb, *src, {x0, y0, 0}, {dw, dh, 1}, {sx0, sy0, 0}, {sw, sh, 1}, 0, 0, 0, 0, 1,
                       nearest && !down ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
        if (const int logo = xsgui::HudLogo(); cx0 > 0 && logo) {   // namco's white, Game Over's (2) near-black: a column of it, stretched
            // 8 in of 512 of the 4:3 part (Game Over's comes wide, the engine's black beside it); namco's over the ones outside it
            // too: the movie's outer columns go lighter in its fade (a TV's overscan hid them)
            const int bw = int(bb.get_width()), s43 = wide ? sw * cw / dw : sw, sl = sx0 + (sw - s43) / 2;
            const int in = std::max(1, s43 / 64), over = logo == 2 ? cx0 : cx0 + in * cw / s43;
            cmd.blit_image(bb, *src, {0, y0, 0}, {over, dh, 1}, {sl + in, sy0, 0}, {1, sh, 1}, 0, 0, 0, 0, 1, VK_FILTER_LINEAR);
            cmd.blit_image(bb, *src, {bw - over, y0, 0}, {over, dh, 1}, {sl + s43 - 1 - in, sy0, 0}, {1, sh, 1}, 0, 0, 0, 0, 1,
                           VK_FILTER_LINEAR);
        }
    }
    uint32_t last_image_w = 0, last_image_h = 0;
    double worst_ms = 0;
    float game_rect[4] = {0, 0, 0, 0};
    const Vulkan::Image* last_live = nullptr;
    uint64_t repeats = 0, behind_skips = 0, acquire_skips = 0, slow_present_skips = 0;
    /* What a present costs (begin_frame to end_frame), averaged.  Where it is most of a display
       refresh (a Windows compositor that throttles a windowed mailbox swapchain to the refresh
       rate: 13-17 ms every vsync in a reporter's GS-only cutscene shots), presenting every vsync
       leaves no time for the frame's own work and the renderer, which also drains the game's
       ring, falls behind: 45 vblanks/s and voices 1-2 s ahead (#3, ev2110-ev2130).  Then present
       at most every other vsync for a while (slow_present_until), and measure again after. */
    double present_avg_ms = 0;
    uint64_t slow_present_until = 0;
    uint64_t last_present_vsync = 0;   // vsyncs at the last Present (the behind-skip limit)
    bool unshown = false;              // the last vsync had a new image, and it was not presented
    /* The last Present's parts (gpu_prof): begin_frame (the wait for an older frame's fence and
       the swapchain acquire), recording the blit, end_frame (submit and queue present).  The
       present stage was most of the slow vsyncs in reporters' Windows logs (#3). */
    double present_ms[3] = {0, 0, 0};
    uint32_t worst_at = 0, slow_frames = 0;

    /* The device's frame advances (Granite frees what an old frame used, waiting for its fence): once a
       vsync, with no command buffer open on either thread.  Present's begin_frame does it itself. */
    bool advanced = false;
    void AdvanceFrame() {
        if (advanced) return;
        dev->next_frame_context();
    }

    /* What comes over the blits, in a render pass on the window's image, which is ready to go there then. */
    template <typename F>
    void Finish(Vulkan::CommandBuffer& cmd, const Vulkan::ImageView& to, bool crt, bool ui, F draw_ui) {
        const bool pass = crt || ui;
        cmd.image_barrier(to.get_image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          to.get_image().is_swapchain_image() ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                          VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                          pass ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT : VK_PIPELINE_STAGE_2_NONE,
                          pass ? VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT : 0);
        if (!pass) return;
        Vulkan::RenderPassInfo rp;
        rp.num_color_attachments = 1;
        rp.color_attachments[0] = &to;
        rp.load_attachments = 1;
        rp.store_attachments = 1;
        cmd.begin_render_pass(rp);
        if (crt) DrawCrt(cmd);
        if (ui) draw_ui();
        cmd.end_render_pass();
    }

    /* False: it did not reach the window, which had no image for it (yet) or is minimized. */
    bool Present(const ScanoutResult& so, bool menu) {
#ifdef XSG_GPU_SDL
        if (!windowed) return true;
        if (!platform->is_alive) SaveAndEnd("window closed");   // (also SIGTERM, which SDL turns into this)
        // Minimized: no present.  Granite's WSI blocks inside begin_frame until the window
        // comes back, and with it the ring stopped draining and the game froze (#3).
        if (platform->minimized || (SDL_GetWindowFlags(platform->win) & SDL_WINDOW_MINIMIZED)) return false;
        const auto c0 = std::chrono::steady_clock::now();
        const uint64_t t0 = xsgprof::g_on ? xsgprof::Now() : 0;
        advanced = true;
        if (!wsi->begin_frame()) { acquire_skips++; return false; }
        const uint64_t t1 = xsgprof::g_on ? xsgprof::Now() : 0;
        auto cmd = dev->request_command_buffer();
        const bool hdr = eg::hdr::On() != eg::hdr::Kind::kNone;
        const Vulkan::Image& window = dev->get_swapchain_view().get_image();
        const Vulkan::ImageView& to = hdr ? eg::hdr::Canvas(window.get_width(), window.get_height()) : dev->get_swapchain_view();
        auto& bb = to.get_image();
        cmd->swapchain_touch_in_stages(VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT);
        cmd->image_barrier(bb, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT, 0,
                           VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        // The engine's picture, or else the paraLLEl-GS scanout (Source).
        bool engine = false;
        const bool menu_up = pcui::Active() || xsgui::HudBackdrop();
        const bool crt = CrtOn() && !menu_up;
        if (!crt) crt_src.reset();
        if (menu_up) BlitBackdrop(*cmd, bb);
        else BlitGame(*cmd, bb, so, true, &engine, crt);
        engine_presents += engine;
        // The in-game menu / overlay (menu/menu.cpp) is drawn over the game image.
        const bool ui = menu && xsgmenu::Visible();
        Finish(*cmd, to, crt, ui, [&] { xsgmenu::Draw(*cmd, bb.get_width(), bb.get_height()); });
        if (hdr) eg::hdr::Encode(*cmd, dev->get_swapchain_view());
        const uint64_t t2 = xsgprof::g_on ? xsgprof::Now() : 0;
        dev->submit(cmd);
        const bool shown = wsi->end_frame();
        {
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - c0).count();
            present_avg_ms = present_avg_ms * 0.875 + ms * 0.125;
            if (present_avg_ms > 9.0 && vsyncs >= slow_present_until) {
                if (!slow_present_until) Log("presents cost %.1f ms (most of a refresh): presenting at most every other vsync", present_avg_ms);
                slow_present_until = vsyncs + 600;   // ten seconds, then every vsync again (and measured)
                present_avg_ms = 0;
            }
        }
        if (xsgprof::g_on) {
            const uint64_t t3 = xsgprof::Now();
            present_ms[0] = double(t1 - t0) * 1e-6;
            present_ms[1] = double(t2 - t1) * 1e-6;
            present_ms[2] = double(t3 - t2) * 1e-6;
        }
        presents++;
        return shown;
#else
        return true;
#endif
    }

    /* ---------------------------------------------------------------- [display] frame_rate
       A thread shows pictures at a rate of its own: the new engine's (it draws its own between the game's, engine/eg_time.h) or the
       newest of the game's, and over them the UI as it was laid out last.  The swapchain is its while it runs, and nothing else: the GSes, the UI, the window
       with its events and the device's frames (AdvanceFrame) stay with the main thread, and so do presents of the old kind,
       which it makes when the swapchain has to be made again.  `lock` covers what both use; Park keeps the thread out of
       the way. */
    struct Shown {                                       // a picture of the game's
        uint32_t vsync = 0;
        int64_t came = 0;
        Vulkan::ImageHandle img;
        int x = 0, y = 0, w = 0, h = 0, lines = 0;       // the part of it to be seen
        bool wide = false;
    };
    struct Output {
        bool on = false;                                 // (the main thread's)
        std::thread thread;
        std::mutex lock;
        std::condition_variable wake, idle;
        bool parked = true, busy = false, remake = false, hidden = false;
        int64_t period = 0;
        std::deque<Shown> pictures;
        std::shared_ptr<const xsgmenu::Drawn> ui;
        bool menu = false;                               // a native menu: the UI over `backdrop`
        Vulkan::ImageHandle backdrop;
        double mouse[2] = {0, 0};                        // xsginput::LookSums
        // the other way: what the thread shows, for what the UI puts into the picture (HudPicture)
        uint32_t older = 0, newer = 0;
        double t = 0, faster = 0;                        // t at `at`, and how much it grows in a ns
        int64_t at = 0, take = 0;                        // take: when the picture after it takes the UI
        // since the last line in the log
        uint32_t shown = 0, missed = 0, late = 0, game = 0;
        double draw_ms = 0, after_ms = 0, after_max = 0;  // a picture of the game's: from there to be shown to shown
        double off_ms = 0, off_max = 0;                   // how far one follows the other from the period
        double pad_ms = 0;                                // the new renderer's: from a pad being read to its step being shown
        uint32_t pads = 0, between = 0;                   // ... and of those, the ones it drew between the game's steps
        int64_t last = 0;
    } out;
    static constexpr int64_t kUiPeriod = 1000000000 / 125;   // at least as long from one layout of the UI to the next, while nothing in it moves
    static constexpr int64_t kUiFastest = 1000000000 / 240;  // ... while something does: once a picture, up to this
    static constexpr int64_t kUiBefore = 1500000;            // as long before a picture takes it
    static constexpr int64_t kUiStill = 100000000;           // nothing moves when it was laid out the same for as long
    uint64_t ui_hash = 0;
    int64_t ui_moved = 0;
    static constexpr int64_t kUnlimited = 1000000;           // as fast as they can be shown, but no more than a thousand a second
    int64_t ui_next = 0, layout_next = 0;

    void Park() {
        std::unique_lock<std::mutex> l(out.lock);
        out.parked = true;
        out.idle.wait(l, [&] { return !out.busy; });
    }
    void Unpark() {
        {
            std::lock_guard<std::mutex> l(out.lock);
            out.parked = !out.on;
        }
        out.wake.notify_all();
    }

    double DisplayRate() const {
#ifdef XSG_GPU_SDL
        if (windowed)
            if (const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(platform->win)); m && m->refresh_rate > 1)
                return m->refresh_rate_denominator ? double(m->refresh_rate_numerator) / m->refresh_rate_denominator : m->refresh_rate;
#endif
        return 60;
    }
    /* Once a vsync: the setting. */
    void SetOutput() {
        static unsigned ver = ~0u;
        static std::string rate;
        const bool changed = ver != xsgcfg::Version();
        if (changed) {
            ver = xsgcfg::Version();
            rate = xsgcfg::Get("display.frame_rate");
        }
        const bool want = rate != "original";
        if (want && (changed || vsyncs % 60 == 0)) {     // (the window may have gone to another display)
            const double hz = rate == "display" ? DisplayRate() : std::max(30, std::atoi(rate.c_str()));
            std::lock_guard<std::mutex> l(out.lock);
            out.period = rate == "unlimited" ? kUnlimited : int64_t(1e9 / hz);
        }
        if (want == out.on) return;
        out.on = want;
        Log("frame rate: %s", rate.c_str());
        if (!want) {
            Park();
            xsgui::HudPicture(0, 0, 0);
            out.pictures.clear();
            out.ui.reset();
            unshown = true;                              // whatever comes next has to be shown here
        } else if (!out.thread.joinable()) {
            out.thread = std::thread([this] { OutputRun(); });
        }
    }

    /* Once a vsync, in place of a present: what there is to be shown from now on. */
    void Give(uint32_t frame, const ScanoutResult& so, bool held) {
        CheckAlive();
        Shown s;
        const Vulkan::Image* const src = Source(so, &s.x, &s.y, &s.w, &s.h, &s.lines, &s.wide);
        if (src) s.img = src == so.image.get() ? so.image : src == pinned.get() ? pinned : eg::Picture();
        static uint64_t gs_seen = ~0ull;
        const bool engine = src && src != so.image.get(), menu_up = pcui::Active() || xsgui::HudBackdrop();
        s.vsync = frame;
        s.came = xsgrate::Ns();
        engine_presents += engine;
        auto ui = xsgmenu::Take();
        bool hidden = false, remake;
#ifdef XSG_GPU_SDL
        hidden = windowed && (platform->minimized || (SDL_GetWindowFlags(platform->win) & SDL_WINDOW_MINIMIZED));
#endif
        {
            std::lock_guard<std::mutex> l(out.lock);
            if (!out.pictures.empty() && out.pictures.back().vsync >= frame) out.pictures.clear();
            const Vulkan::Image* const last = out.pictures.empty() ? nullptr : out.pictures.back().img.get();
            if (src && !held && (engine ? src != last : gs_seen != gs_changes)) {
                last_image_w = uint32_t(s.w), last_image_h = uint32_t(s.h);
                out.pictures.push_back(std::move(s));
                while (out.pictures.size() > 8) out.pictures.pop_front();
                out.game++;
            }
            gs_seen = gs_changes;
            out.ui = std::move(ui);
            out.menu = menu_up;
            out.backdrop = backdrop;
            out.hidden = hidden;
            remake = (out.remake || xsg_wsi_present_failed.exchange(false)) && !out.hidden;
        }
        if (remake) {
            Park();
            Present(so, true);
            out.remake = false;
        }
        Unpark();
    }
    void CheckAlive() {
#ifdef XSG_GPU_SDL
        if (!windowed || platform->is_alive) return;
        SaveAndEnd("window closed");
#endif
    }
    /* Every end of xsg-gpu but a lost card's (lost.cpp) and a crash: the window closed (or SIGTERM, as Steam
       and the game's own end send it), the title's or the menu's Quit, the game gone.  A change of the last
       moments to settings.ini and the pipelines compiled since the last save written first (PipelineCacheSave
       waits at most 1.5 s for those being compiled, inside the 2 s the game gives before SIGKILL), then _Exit,
       as the threads still use the device; the game sees the process go and exits too.  Once: two threads
       can get here. */
    [[noreturn]] void SaveAndEnd(const char* why) {
        static std::atomic<bool> ending{false};
        if (ending.exchange(true))
            for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));   // the first one exits
        Log("%s: saving and ending", why);
        xsginput::Quit();
        xsgcfg::SaveTick(true);
        if (dev) PipelineCacheSave(*dev, true);
        xsgbye::Leave();
        std::_Exit(0);
    }

    void OutputRun() {
        using xsgrate::Ns;
        Util::register_thread_index(2);
        Util::set_current_thread_name("frame rate");
#ifdef _WIN32
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
        struct { Vulkan::ImageHandle img; double t = 0; uint64_t ui = 0; uint32_t w = 0, h = 0; bool menu = false; } last;
        Vulkan::ImageHandle away;                        // without a window: where they go
        uint32_t last_older = 0;
        int64_t next = 0, cost = 2000000;                // when the next one is for; how long it takes to make
        for (;;) {
            int64_t period;
            {
                std::unique_lock<std::mutex> l(out.lock);
                if (out.parked) last = {};               // (perhaps for good: it holds no picture then)
                out.busy = false;
                out.idle.notify_all();
                out.wake.wait(l, [&] { return !(out.parked || out.hidden || out.remake); });
                out.busy = true;
                period = out.period;
            }
            next += period;
            const int64_t lead = std::min(cost, period);
            if (const int64_t now = Ns(); next < now + lead) {
                if (next < now) out.late++;
                next = now + lead;
            }
            xsgrate::SleepFor(next - lead - Ns());       // (the margin in `cost` is for its lateness)

            const int64_t began = Ns();
            Shown a;
            std::shared_ptr<const xsgmenu::Drawn> ui;
            Vulkan::ImageHandle back;
            double mouse[2];
            bool menu;
            {
                std::lock_guard<std::mutex> l(out.lock);
                while (out.pictures.size() > 1) out.pictures.pop_front();   // the newest, as soon as it is there
                if (!out.pictures.empty()) a = out.pictures.front();
                ui = out.ui;
                menu = out.menu;
                back = out.backdrop;
                mouse[0] = out.mouse[0], mouse[1] = out.mouse[1];
                out.older = out.newer = 0, out.t = 0, out.at = next, out.faster = 0, out.take = next + period - lead;
            }
            // the new renderer knows the game's steps itself (engine/eg_time.h)
            eg::Seen seen;
            eg::Steered(xsginput::Steered());
            const Vulkan::ImageHandle own = menu ? Vulkan::ImageHandle() : eg::Show(next, mouse, &seen);
            if (own) {
                a.x = a.y = 0, a.w = int(own->get_width()), a.h = int(own->get_height()), a.lines = 448, a.wide = xsgshape::WideW() > kNarrowW && !eg::Narrow(*own);
                std::lock_guard<std::mutex> l(out.lock);
                out.older = seen.older, out.newer = seen.newer, out.t = seen.t, out.faster = seen.faster;
            }
            Vulkan::ImageHandle img = own ? own : a.img;
            double t = own ? seen.sign : 0;

            // the same again?
            uint32_t w = ui_w, h = ui_h;
#ifdef XSG_GPU_SDL
            if (windowed) w = platform->w, h = platform->h;
#endif
            const uint64_t hash = xsgmenu::UiHash(ui.get());
            if (img.get() == last.img.get() && t == last.t && hash == last.ui && w == last.w && h == last.h && menu == last.menu) continue;

            int64_t waited = Ns();
#ifdef XSG_GPU_SDL
            if (windowed)
                if (const int r = wsi->xsg_begin(100000000); r) {
                    out.missed++;
                    std::lock_guard<std::mutex> l(out.lock);
                    out.remake = r == 2;
                    continue;
                }
#endif
            waited = Ns() - waited;                      // for the display, with fifo
            auto cmd = dev->request_command_buffer();
            if (!windowed && (!away || away->get_width() != w || away->get_height() != h || away->get_format() != eg::hdr::Format())) {
                auto ci = Vulkan::ImageCreateInfo::render_target(w, h, eg::hdr::Format());
                ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
                ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
                away = dev->create_image(ci);
            }
            const bool hdr = eg::hdr::On() != eg::hdr::Kind::kNone;
            const Vulkan::ImageView& shown = windowed ? dev->get_swapchain_view() : away->get_view();
            const Vulkan::ImageView& to = hdr ? eg::hdr::Canvas(shown.get_image().get_width(), shown.get_image().get_height()) : shown;
            const Vulkan::Image& bb = to.get_image();
            constexpr auto Blit = VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT;
            if (windowed) cmd->swapchain_touch_in_stages(Blit);
            cmd->image_barrier(bb, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, Blit, 0, Blit, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            const bool crt = CrtOn() && !menu;
            if (!crt) crt_src.reset();
            float rect[4];
            if (menu) BlitBackdrop(*cmd, bb, back.get());
            else BlitPicture(*cmd, bb, img.get(), a.x, a.y, a.w, a.h, a.lines, a.wide, true, crt, rect);
            Finish(*cmd, to, crt, ui != nullptr, [&] { xsgmenu::Draw(*cmd, *ui, bb.get_width(), bb.get_height()); });
            if (hdr) eg::hdr::Encode(*cmd, shown);
            dev->submit(cmd);
            if (hdr && !windowed) eg::hdr::Look(*dev, shown.get_image());
            dev->flush_frame();
            const int64_t made = Ns() - waited;
            cost += (std::min<int64_t>(made - began + 500000, 20000000) - cost) / 8;
            if (period > kUnlimited) xsgrate::SleepUntil(next);
#ifdef XSG_GPU_SDL
            if (windowed && !wsi->xsg_end()) { out.missed++; continue; }
#endif
            const int64_t gone = Ns();
            if (const double off = std::fabs(double(gone - out.last - period)) * 1e-6; off < 100) {
                out.off_ms += off;
                out.off_max = std::max(out.off_max, off);
            }
            out.last = gone;
            last.img = img, last.t = t, last.ui = hash, last.w = w, last.h = h, last.menu = menu;
            if (own) eg::Presented(), out.pad_ms += double(gone - seen.moment) * 1e-6, out.pads++, out.between += seen.between;
            xsgmenu::Presented();
            // [debug] frame_rate_log: when it went (ms), what it shows of the game (the vblanks before and after it, and how far between), and the
            // third-person camera: where, its direction, the mouse it follows
            static FILE* const trace = xsgcfg::CStr("debug.frame_rate_log") ? std::fopen(xsgcfg::CStr("debug.frame_rate_log"), "w") : nullptr;
            if (trace) {
                if (own) std::fprintf(trace, "%.3f %u %u %.3f 2 %.3f %.1f %.1f\n", double(gone) * 1e-6, seen.older, seen.newer, seen.t, double(gone - seen.moment) * 1e-6, mouse[0], mouse[1]);
                else std::fprintf(trace, "%.3f %u %u 0 0\n", double(gone) * 1e-6, a.vsync, a.vsync);
                if (presents % 64 == 0) std::fflush(trace);
            }
            presents++;
            out.shown++;
            out.draw_ms += double(made - began) * 1e-6;
            if (a.img && a.vsync != last_older) {        // this one of the game's is up now
                last_older = a.vsync;
                const double after = double(next - a.came) * 1e-6;
                out.after_ms += after;
                out.after_max = std::max(out.after_max, after);
            }
        }
    }
    void OutputLog() {
        static int64_t then = 0;
        const int64_t now = xsgrate::Ns();
        const double s = double(now - then) * 1e-9;
        then = now;
        std::lock_guard<std::mutex> l(out.lock);
        Output& o = out;
        Log("frame rate: %.1f pictures/s, the game's %.1f (%.2f ms of CPU each); the game's shown %.1f ms after they came (at most %.1f); "
            "spacing off by %.2f ms (at most %.1f), %u without an image of the window's, %u late",
            o.shown / s, o.game / s, o.shown ? o.draw_ms / o.shown : 0, o.game ? o.after_ms / o.game : 0, o.after_max,
            o.shown ? o.off_ms / o.shown : 0, o.off_max, o.missed, o.late);
        if (o.pads) Log("engine: a step is shown %.1f ms after its pad was read; %u pictures drawn between the game's steps", o.pad_ms / o.pads, o.between);
        o.pad_ms = 0, o.pads = o.between = 0;
        o.shown = o.missed = o.late = o.game = 0;
        o.draw_ms = o.after_ms = o.after_max = o.off_ms = o.off_max = 0;
    }

    /* The game image (fitted into w x h, or at its own size when w = 0),
       optionally with the menu over it, as a PNG.  Waits for the GPU. */
    void WritePngOf(const ScanoutResult& so, const std::string& path, uint32_t w, uint32_t h, bool menu) {
        if (gs_on) gs.flush();   // submits paraLLEl-GS's vsync command buffer (the scanout) before ours reads it
        int sx0, sy0, sw, sh, src_h;
        if (!Source(so, &sx0, &sy0, &sw, &sh, &src_h) && !(menu && w && h)) { Log("screenshot: no image yet"); return; }
        if (!w || !h) {   // the game image at the window's display aspect, at least its own size
            h = uint32_t(sh);
            int dw, dh;
            Fit(1 << 20, int(h), int(h), &dw, &dh);
            w = aspect == "stretch" ? uint32_t(sw) : uint32_t(dw);
        }
        Vulkan::ImageCreateInfo ii = Vulkan::ImageCreateInfo::render_target(w, h, VK_FORMAT_R8G8B8A8_UNORM);
        ii.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ii.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
        auto img = dev->create_image(ii);
        Vulkan::BufferCreateInfo bi = {};
        bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        bi.domain = Vulkan::BufferDomain::CachedHost;
        bi.size = VkDeviceSize(w) * h * 4;
        auto buf = dev->create_buffer(bi);
        auto cmd = dev->request_command_buffer();
        cmd->image_barrier(*img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                           VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        if (menu && (pcui::Active() || xsgui::HudBackdrop())) BlitBackdrop(*cmd, *img);
        else BlitGame(*cmd, *img, so, true, nullptr);
        if (menu && xsgmenu::Visible()) {
            cmd->image_barrier(*img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                               VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                               VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                               VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            Vulkan::RenderPassInfo rp;
            rp.num_color_attachments = 1;
            rp.color_attachments[0] = &img->get_view();
            rp.load_attachments = 1;
            rp.store_attachments = 1;
            cmd->begin_render_pass(rp);
            xsgmenu::Draw(*cmd, w, h);
            cmd->end_render_pass();
            cmd->image_barrier(*img, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                               VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        } else {
            cmd->image_barrier(*img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                               VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        }
        cmd->copy_image_to_buffer(*buf, *img, 0, {}, {w, h, 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
        cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                     VK_ACCESS_HOST_READ_BIT);
        Vulkan::Fence fence;
        dev->submit(cmd, &fence);
        fence->wait();
        const uint8_t* px = static_cast<const uint8_t*>(dev->map_host_buffer(*buf, Vulkan::MEMORY_ACCESS_READ_BIT));
        std::vector<uint8_t> rgb(size_t(w) * h * 3);
        for (size_t i = 0; i < size_t(w) * h; ++i) {
            rgb[i * 3] = px[i * 4];
            rgb[i * 3 + 1] = px[i * 4 + 1];
            rgb[i * 3 + 2] = px[i * 4 + 2];
        }
        dev->unmap_host_buffer(*buf, Vulkan::MEMORY_ACCESS_READ_BIT);
        if (size_t sl = path.rfind('/'); sl != std::string::npos && sl > 0) {
            std::string d = path.substr(0, sl);
            for (size_t i = 1; i <= d.size(); ++i)
                if (i == d.size() || d[i] == '/') ::mkdir(d.substr(0, i).c_str(), 0755);
        }
        // a test's picture: the same pixels, packed less tightly (trying every filter on each line took most of a shot's 0.15 s)
        static const bool quick = xsgcfg::GetBool("debug.headless");
        stbi_write_force_png_filter = quick ? 1 : -1;
        stbi_write_png_compression_level = quick ? 5 : 8;
        bool ok = stbi_write_png(path.c_str(), int(w), int(h), 3, rgb.data(), int(w * 3)) != 0;
        Log("%s %s (%ux%u)", ok ? "wrote" : "FAILED to write", path.c_str(), w, h);
    }

    /* The displayed buffer as 512x448 RGB24, decoded from local memory the way
       gs_bridge.cpp's StreamFrame does it for the software GS. */
    void Stream() {
        const auto& priv = gs.get_priv_register_state();
        auto P = [&](uint32_t off) { return priv.qwords_lo[(off >> 4) * 2]; };
        const uint64_t pmode = P(0x00);
        int circ = (pmode & 1) ? 1 : (pmode & 2) ? 2 : 1;
        uint64_t dispfb = P(circ == 1 ? 0x70 : 0x90), display = P(circ == 1 ? 0x80 : 0xA0);
        if (circ == 1 && dispfb == 0 && display == 0) dispfb = P(0x90);
        uint32_t fbp = uint32_t(dispfb & 0x1ff), fbw = uint32_t(dispfb >> 9) & 63, psm = uint32_t(dispfb >> 15) & 31;
        uint32_t dbx = uint32_t(dispfb >> 32) & 0x7ff, dby = uint32_t(dispfb >> 43) & 0x7ff;
        if (!fbw) fbw = 8;
        if (!gs_on) return;
        const uint8_t* vram = static_cast<const uint8_t*>(gs.map_vram_read(0, 4u << 20));
        std::vector<uint8_t> v(512 * 448 * 3);
        for (uint32_t y = 0; y < 448; ++y)
            for (uint32_t x = 0; x < 512; ++x) {
                uint32_t px = Pixel(vram, fbp, fbw, psm, x + dbx, y + dby);
                uint8_t* o = &v[(size_t(y) * 512 + x) * 3];
                o[0] = uint8_t(px); o[1] = uint8_t(px >> 8); o[2] = uint8_t(px >> 16);
            }
        std::lock_guard<std::mutex> l(g_stream->m);
        g_stream->buf.swap(v);
        g_stream->ready = true;
        g_stream->cv.notify_one();
    }

    unsigned live_version = 0;
    /* The window's shape: how wide the engine's picture is, which the game has to know (it culls what is off it). */
    void SetShape() {
        int w = int(ui_w), h = int(ui_h);
#ifdef XSG_GPU_SDL
        if (windowed) { w = int(platform->w); h = int(platform->h); }
#endif
        xsgshape::SetWindow(w, h);
        auto* s = reinterpret_cast<GpuSettings*>(reinterpret_cast<uint8_t*>(shm) + XSG_GPU_SETTINGS_OFF);
        __atomic_store_n(&s->wide_w, uint32_t(xsgshape::WideW()), __ATOMIC_RELAXED);
    }
    /* Settings the menu changes take effect here, with no restart: hi-res scanout. */
    void ApplyLive() {
        if (xsgcfg::Version() == live_version) return;
        live_version = xsgcfg::Version();
        hires = boot_ssaa >= 4 && xsgcfg::GetBool("renderer.hires_scanout");
    }



    /* EXTWRITE: the PCRTC writes the picture of the circuit EXTBUF.FBIN names
       back into local memory at EXTBUF.  The game's field interpolation (defocus
       type 9) displays that buffer on circuit 1, so without the write-back it
       shows stale memory (gray).  Done here as a local->local transfer of the
       whole frame (the PS2 writes it field by field). */
    void ExtWrite() {
        const auto& pr = gs.get_priv_register_state();
        const uint64_t extwrite = pr.qwords_lo[(0xd0 >> 4) * 2];
        if (!(extwrite & 1)) return;
        const uint64_t extbuf = pr.qwords_lo[(0xb0 >> 4) * 2], extdata = pr.qwords_lo[(0xc0 >> 4) * 2];
        const uint64_t dispfb = pr.qwords_lo[(((extbuf >> 20) & 3) == 1 ? 0x90 : 0x70) >> 4 << 1];
        const uint64_t sbp = (dispfb & 0x1ff) << 5, sbw = (dispfb >> 9) & 0x3f, psm = (dispfb >> 15) & 0x1f;
        const uint64_t sx = (dispfb >> 32) & 0x7ff, sy = (dispfb >> 43) & 0x7ff;
        const uint64_t dbp = extbuf & 0x3fff, dbw = (extbuf >> 14) & 0x3f;
        const uint64_t w = ((extdata >> 32) & 0xfff) + 1;
        uint64_t h = ((extdata >> 44) & 0x7ff) + 1;
        if (!((extbuf >> 22) & 1)) h *= 2;   // WFFMD 0: one field per vsync, both fields together
        if (sbp == dbp || !sbw || !dbw) return;
        const uint64_t q[10] = {
            4 | (1ull << 15) | (1ull << 60), 0xe,                                // GIFtag A+D x4, EOP
            sbp | sbw << 16 | psm << 24 | dbp << 32 | dbw << 48 | psm << 56, 0x50,   // BITBLTBUF
            sx | sy << 16, 0x51,                                                 // TRXPOS
            w | h << 32, 0x52,                                                   // TRXREG
            2, 0x53};                                                            // TRXDIR local->local
        gs.gif_transfer(2, q, sizeof q);
    }

    /* field | GPU_VSYNC_HELD: the game stands still under the system screen or in the background.  There is
       no new picture, and the last one is kept as it is; the input, the UI and the present go on. */
    void Vsync(uint32_t frame, uint32_t field) {
        const bool held = (field & GPU_VSYNC_HELD) != 0;
        field &= 1;
        uint64_t pt[8] = {xsgprof::g_on ? xsgprof::Now() : 0};
        auto mark = [&](int i) { if (xsgprof::g_on) pt[i] = xsgprof::Now(); };
        advanced = false;
        ThumbPoll();
        SetShape();
        SetOutput();
        if (!held) ApplyLive();
        xsgaudio::Poll();
        const bool alone = eg::Alone() || !gs_on;
        if (!held) {
            int tw = int(ui_w), th = int(ui_h), pw, ph;
#ifdef XSG_GPU_SDL
            if (windowed) tw = int(platform->w), th = int(platform->h);
#endif
            Fit(tw, th, 448, &pw, &ph);
            eg::Vsync(frame, uint32_t(xsgshape::WideW()), xsgshape::ScaleWanted(), uint32_t(pw), uint32_t(ph), pcui::Active() || xsgui::HudBackdrop());
        }
        mark(1);
        VSyncInfo info = {};
        info.phase = field;
        info.dst_layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        info.dst_stage = VK_PIPELINE_STAGE_2_BLIT_BIT;
        info.dst_access = VK_ACCESS_2_TRANSFER_READ_BIT;
        info.adapt_to_internal_horizontal_resolution = true;
        info.force_progressive = true;
        info.anti_blur = true;
        info.high_resolution_scanout = hires != 0;
        ScanoutResult so = last_so;
        if (!held && !alone) {
            ExtWrite();
            gs.flush();
            mark(6);
            so = gs.vsync(info);
        } else {
            mark(6);
        }
        mark(2);
        xsginput::BeginFrame(uint32_t(vsyncs));   // not the game's: it may stand still
        const xsgmenu::Stats st = Input(so);
        mark(3);
        if (out.on) FollowPicture(xsgrate::Ns());
        xsgmenu::Frame(frame, st);
        /* The large map opens here (ui/minimap.cpp), not by the game, whose menus ask for their backdrop: it takes its own of the
           picture before it, or it opened over whatever the last menu left (the title's, after a load). */
        static bool map_was = false;
        if (xsgui::MapUp() && !map_was) TakeBackdrop();
        map_was = xsgui::MapUp();
        mark(4);
        if (out.on) {
            ui_next = layout_next = LayoutNext(xsgrate::Ns());
            Give(frame, so, held);
        } else {
            Decide(frame, so);
        }
        mark(5);
        if (xsgprof::g_on) {
            const double tot = double(pt[5] - pt[0]) * 1e-6;
            if (tot > 12.0)
                Log("[prof] slow vsync %u: %.1f ms = engine %.1f, gs %.1f (flush %.1f), input %.1f, menu/ui %.1f, present %.1f"
                    " (begin-frame %.1f, record %.1f, end-frame %.1f)", frame, tot,
                    double(pt[1] - pt[0]) * 1e-6, double(pt[2] - pt[1]) * 1e-6, double(pt[6] - pt[1]) * 1e-6, double(pt[3] - pt[2]) * 1e-6,
                    double(pt[4] - pt[3]) * 1e-6, double(pt[5] - pt[4]) * 1e-6, present_ms[0], present_ms[1], present_ms[2]);
        }
        After(frame, so, st);
    }

    /* The window's events and the pad, and what the UI is told for its next frame. */
    xsgmenu::Stats Input(const ScanoutResult& so) {
#ifdef XSG_GPU_SDL
        if (windowed) platform->poll_input();
        if (windowed && platform->hdr_changed) {
            platform->hdr_changed = false;
            Park();
            ApplyHdr();
            Unpark();
        }
        if (!windowed) {   // headless: the test hooks' synthetic events, through the menu first like the window's
            SDL_Event e;
            if (SDL_WasInit(SDL_INIT_EVENTS))
                while (SDL_PollEvent(&e))
                    if (!xsgmenu::Event(e)) xsginput::Event(e);
        }
#endif
        xsginput::Publish();
        // the UI: input, settings, layout for this frame's target
        xsgmenu::Stats st;
        st.windowed = windowed;
#ifdef XSG_GPU_SDL
        if (st.windowed) {
            st.target_w = platform->w;
            st.target_h = platform->h;
        }
#endif
        if (!st.windowed) st.target_w = ui_w, st.target_h = ui_h;   // the UI is laid out as in a window of [debug] ui_size
        if (!st.windowed || out.on) {
            const int tw = int(st.target_w), th = int(st.target_h);
            int dw, dh;
            Fit(tw, th, 448, &dw, &dh);
            const int cw = Widescreen() ? dw * kNarrowW / xsgshape::WideW() : dw;
            game_rect[0] = float((tw - cw) / 2); game_rect[1] = float((th - dh) / 2);
            game_rect[2] = float(cw); game_rect[3] = float(dh);
        }
        st.image_w = last_image_w;
        st.image_h = last_image_h;
        st.scan_w = so.image ? so.image->get_width() : 0;
        st.scan_h = so.image ? so.image->get_height() : 0;
        st.present = PresentName();
        st.ring_used = __atomic_load_n(&shm->wpos, __ATOMIC_RELAXED) - __atomic_load_n(&shm->rpos, __ATOMIC_RELAXED);
        st.ring_size = XSG_GPU_RING;
        st.vsyncs = vsyncs;
        st.game_x = game_rect[0]; st.game_y = game_rect[1]; st.game_w = game_rect[2]; st.game_h = game_rect[3];
        st.engine_on = eg::On();
        st.own_rate = out.on;
        st.game_rate = game_rate;
        return st;
    }
    /* No message from the game for 100 ms (frame_rate off; with it UiTick does this): the window's events,
       so that its closing, and SIGTERM, which SDL makes one, are seen while the game sends nothing, as
       when it ends (gpu_client.cpp StopChild) or hangs. */
    void Idle() {
#ifdef XSG_GPU_SDL
        if (!windowed) return;
        platform->poll_input();
        CheckAlive();
#endif
    }
    /* Between two vsyncs ([display] frame_rate): the UI, more often than the game's pictures; and the mouse for each picture of ours
       while it turns the camera. */
    void UiTick() {
        const int64_t now = xsgrate::Ns();
        const bool looking = xsginput::Looking();
        CheckAlive();
        const xsgmenu::Stats st = Input(last_so);
        double mouse[2];
        xsginput::LookSums(&mouse[0], &mouse[1]);
        const bool lay_out = now >= layout_next - 500000;
        std::shared_ptr<const xsgmenu::Drawn> ui;
        if (lay_out) {
            FollowPicture(now);
            xsgmenu::Frame(last_frame, st);
            ui = xsgmenu::Take();
            layout_next = LayoutNext(now);
        }
        ui_next = looking ? std::min(layout_next, now + std::max<int64_t>(out.period, 2000000)) : layout_next;
        std::lock_guard<std::mutex> l(out.lock);
        out.mouse[0] = mouse[0], out.mouse[1] = mouse[1];
        if (!lay_out) return;
        out.ui = std::move(ui);
        out.menu = pcui::Active() || xsgui::HudBackdrop();
        out.backdrop = backdrop;
    }
    /* When the UI is laid out next, after it was now.  While something in it moves (an animation, the pointer), for each picture shown,
       just before that takes it (the thread's times, which are regular), up to kUiFastest a second; otherwise kUiPeriod on. */
    int64_t LayoutNext(int64_t now) {
        if (const uint64_t h = xsgmenu::UiHash(); h != ui_hash) ui_hash = h, ui_moved = now;
        std::lock_guard<std::mutex> l(out.lock);
        if (now - ui_moved >= kUiStill || out.period <= 0) return now + kUiPeriod;
        if (out.period < kUiFastest) return now + kUiFastest;
        int64_t take = out.take;                         // the picture that takes what was laid out now
        if (take <= now) take += ((now - take) / out.period + 1) * out.period;
        return std::max(take + out.period - kUiBefore, now + kUiFastest);
    }
    /* What is laid out now is shown with the next pictures. */
    void FollowPicture(int64_t now) {
        std::lock_guard<std::mutex> l(out.lock);
        xsgui::HudPicture(out.on ? out.older : 0, out.newer, float(std::clamp(out.t + double(now + out.period - out.at) * out.faster, 0.0, out.t > 1 ? 2.0 : 1.0)));   // (past 1: the new renderer's, on to what is next)
    }
    uint32_t last_frame = 0;
    float game_rate = 0;

    /* Whether this vsync's picture is presented. */
    void Decide(uint32_t frame, const ScanoutResult& so) {
        // A 30 fps scene shows each frame for two vsyncs: the engine's picture is then the
        // same image, and presenting it again only doubles the present work.
        // The UI drawn over it counts too: a menu over a still 3D background (the camp menu's
        // Game Options) went on showing the frame of its slide-in for seconds (#8).
        static uint64_t last_ui = 0;
        const uint64_t ui = xsgmenu::UiHash();
        const bool ui_same = ui == last_ui;
        last_ui = ui;
        bool repeat = false;
        if (eg::On()) {
            const Vulkan::Image* live = eg::Picture().get();
            repeat = live && live == last_live && ui_same;
            last_live = live;
        } else {
            last_live = nullptr;
        }
        // The same for a frame the GS alone draws: no message but the vsync
        // tick since the last present (no GIF data, no display registers, no UI) is the same image.  Presenting it again
        // can cost a whole refresh (a throttled mailbox on Windows): with the GS work that ran
        // past 16.7 ms a vsync, the game fell to 45 vblanks/s in GS-only cutscene shots and the
        // voices, which keep real time, drifted 1-2 s ahead (#3, ev2130).
        static uint64_t last_gs_changes = ~0ull;
        if (!repeat) repeat = gs_changes == last_gs_changes && ui_same;
        last_gs_changes = gs_changes;
        // Behind the game by more than a vblank: process the ring instead of presenting.  A
        // present can cost a whole display refresh (FIFO, or a compositor that throttles
        // mailbox, as on Windows), and when that is slower than the game's 60 Hz the ring
        // backs up and the game waits on it (issue #3).  The display drops a frame instead.
        // Never more than three in a row, though: a renderer that cannot catch up at all (the game
        // throttled by the full ring, a steady two-plus vblanks ahead) skipped every present and
        // froze the window while the game ran on (#3).
        const bool behind = int32_t(__atomic_load_n(&shm->game_vblank, __ATOMIC_ACQUIRE) - frame) >= 2 &&
                            vsyncs - last_present_vsync < 4;
        present_ms[0] = present_ms[1] = present_ms[2] = 0;
        const bool slow_present = vsyncs < slow_present_until &&
                                  vsyncs - last_present_vsync < 2;
        if (xsg_wsi_present_failed.exchange(false)) unshown = true;
        repeat &= !unshown;   // (the image before this one never reached the window)
        unshown = false;
        if (behind) behind_skips++, unshown = !repeat;
        else if (repeat) repeats++;
        else if (slow_present) slow_present_skips++, unshown = true;
        else if (Present(so, true)) last_present_vsync = vsyncs;
        else unshown = true;
    }

    /* What is left of a vsync when its picture is on its way. */
    void After(uint32_t frame, const ScanoutResult& so, const xsgmenu::Stats& st) {
        const bool shots = !shot_path.empty() || !ui_shots.empty();
        if (shots && out.on) Park();
        if (!shot_path.empty()) {
            WritePngOf(so, shot_path, 0, 0, false);
            shot_path.clear();
        }
        bool moved = false;
        for (const std::string& line : ui_shots) {
            // hold=KEY=VALUE: a setting for the rest of the run (cfg.h Hold), for the shots after it: one moment drawn with a setting and without
            if (const size_t eq = line.find('=', 5); !line.compare(0, 5, "hold=") && eq != std::string::npos) {
                xsgcfg::Hold(line.substr(5, eq - 5).c_str(), line.substr(eq + 1));
                continue;
            }
            // PATH|t: the picture and the UI at t between the game's last two steps, as a screen faster than the game shows them then
            const size_t bar = line.rfind('|');
            const std::string p = line.substr(0, bar), part = p + ".part";
            eg::Seen seen;
            if (bar != std::string::npos && (pinned = eg::ShowAt(std::atof(line.c_str() + bar + 1), &seen)))
                xsgui::HudPicture(seen.older, seen.newer, float(seen.t)), xsgmenu::Frame(frame, st);
            WritePngOf(so, part, st.target_w, st.target_h, true);
            moved |= bool(pinned);
            pinned.reset();
            std::remove(p.c_str());
            std::rename(part.c_str(), p.c_str());   // whole when it appears
        }
        ui_shots.clear();
        if (moved) out.on ? FollowPicture(xsgrate::Ns()) : xsgui::HudPicture(0, 0, 0);     // (the UI follows the pictures again)
        if (shots && out.on) Unpark();
        last_so = so;
        last_frame = frame;
        AdvanceFrame();
        if (StreamWants()) Stream();
        vsyncs++;
        __atomic_store_n(&shm->vsyncs_done, uint32_t(vsyncs), __ATOMIC_RELEASE);
        {   // frame-time spikes (the 600-vsync average hides them): worst frame, frames over 20 ms
            static auto last = std::chrono::steady_clock::now();
            const auto now = std::chrono::steady_clock::now();
            const double ms = std::chrono::duration<double, std::milli>(now - last).count();
            last = now;
            if (ms > worst_ms) { worst_ms = ms; worst_at = frame; }
            slow_frames += ms > 20.0;
        }
        {   // save the pipeline cache every 10 s while it grows (by time: with a cold cache the
            // renderer can be slow enough that 600 vsyncs take minutes, issue #3)
            static auto last_save = std::chrono::steady_clock::now();
            const auto now = std::chrono::steady_clock::now();
            if (dev && now - last_save > std::chrono::seconds(10)) { last_save = now; PipelineCacheSave(*dev); }
        }
        if (out.on && vsyncs % 60 == 0) {
            static int64_t then = 0;
            static uint32_t had = 0;
            const int64_t now = xsgrate::Ns();
            const uint32_t n = out.game;
            if (n >= had) game_rate = float(double(n - had) * 1e9 / double(now - then));
            then = now, had = n;
        }
        if (out.on && vsyncs % (xsgprof::g_on ? 120 : 600) == 0) OutputLog();
        if (vsyncs % 600 == 0) {
            double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            Log("vsync %u: %.1f vsyncs/s, %.1f MB/s GIF, %llu presents (%llu of the engine's picture); worst %.1f ms at vsync %u, %u over 20 ms, %llu repeats not presented, %llu skipped behind the game, %llu skipped with no swapchain image, %llu skipped for slow presents, %u audio underruns", frame,
                600.0 / s, gif_bytes / s / 1e6, (unsigned long long)presents, (unsigned long long)engine_presents, worst_ms,
                worst_at, slow_frames, (unsigned long long)repeats, (unsigned long long)behind_skips,
                (unsigned long long)acquire_skips, (unsigned long long)slow_present_skips, xsgaudio::Underruns());
            if (xsgprof::g_on && gs_on) {   // GPU time of the GS emulation (paraLLEl-GS) per vsync, by stage
                static const char* names[] = {"sync-host-vram", "copy-vram", "palette", "tex-upload", "setup",
                                              "binning", "shading", "readback", "vsync"};
                static double prev[int(TimestampType::Count)];
                char b[512];
                int n = std::snprintf(b, sizeof b, "[prof] GS on the GPU per vsync:");
                double tot = 0;
                for (int i = 0; i < int(TimestampType::Count); ++i) {
                    const double t = gs.get_accumulated_timestamps(TimestampType(i));
                    const double d = (t - prev[i]) * 1000.0 / 600.0;
                    prev[i] = t;
                    tot += d;
                    n += std::snprintf(b + n, sizeof b - n, " %s %.2f", names[i], d);
                }
                std::snprintf(b + n, sizeof b - n, "; total %.2f ms", tot);
                Log("%s", b);
            }
            worst_ms = 0;
            slow_frames = 0;
            t0 = std::chrono::steady_clock::now();
            gif_bytes = 0;
        }
    }

    /* GPU_MSG_SETUP (port/docs/SETUP.md): the first-run setup screen, drawn and presented here at
       ~60 Hz until the user continues with a valid disc image or quits; the game waits for the
       reply.  Closing the window ends xsg-gpu, and the game with it. */
    void Setup(const GpuSetupReq& req) {
        GpuSetupReply* out = reinterpret_cast<GpuSetupReply*>(reply);
        std::memset(out, 0, sizeof *out);
        std::string tried(req.path, strnlen(req.path, sizeof req.path)),
            dir(req.search_dir, strnlen(req.search_dir, sizeof req.search_dir));
#ifdef XSG_GPU_SDL
        const char* const test = xsgcfg::CStr("debug.menu_test_set");   // headless, the test hook presses its buttons
        if (!windowed && !(test && std::strstr(test, "SETUP="))) {
            Log("setup: no window (headless); set [game] iso in %s", xsgcfg::Path().c_str());
            out->ok = 2;
            return;
        }
        Log("setup: no usable disc image (reason %u, '%s'): the setup screen", req.reason, tried.c_str());
        SetShape();
        xsgmenu::SetupBegin(int(req.reason), tried, dir);
        std::string path;
        int r = 0;
        for (uint32_t n = 1; !r; ++n) {
            const auto t = std::chrono::steady_clock::now();
            xsginput::BeginFrame(n);
            if (windowed) platform->poll_input();
            else if (SDL_WasInit(SDL_INIT_EVENTS)) {   // headless: [debug] input_test's synthetic events, as the main loop's
                SDL_Event e;
                while (SDL_PollEvent(&e)) xsgmenu::Event(e);
            }
            if (windowed && !platform->is_alive) SaveAndEnd("setup: window closed");
            if (getppid() != g_parent) SaveAndEnd("setup: game went away");
            xsgmenu::Stats st;
            st.windowed = windowed;
            st.target_w = windowed ? platform->w : ui_w;
            st.target_h = windowed ? platform->h : ui_h;
            st.vsyncs = n;
            st.present = PresentName();
            xsgmenu::Frame(n, st);
            r = xsgmenu::SetupResult(&path);
            Present(ScanoutResult{}, true);
            if (!windowed) dev->next_frame_context();
            if (!shot_path.empty()) WritePngOf(ScanoutResult{}, shot_path, st.target_w, st.target_h, true), shot_path.clear();
            std::this_thread::sleep_until(t + std::chrono::microseconds(16667));
        }
        if (r > 0) {
            out->ok = 1;
            std::snprintf(out->path, sizeof out->path, "%s", path.c_str());
            Log("setup: %s (saved as [game] iso in %s)", path.c_str(), xsgcfg::Path().c_str());
        } else {
            Log("setup: quit");
        }
#else
        out->ok = 2;
#endif
    }

    /* The game stopped with a fault (port/runtime/crash.c) and waits for this process to end: the crash screen in place of
       its picture until the player closes it, then the end.  Headless nobody reads it: 90 frames of it, for a test's
       picture (menu_test_set counts on from the game's vblank of the fault), and the end. */
    bool Stopped() const {
        const auto* c = reinterpret_cast<const GpuCrash*>(reinterpret_cast<const uint8_t*>(shm) + XSG_GPU_CRASH_OFF);
        return __atomic_load_n(&c->state, __ATOMIC_ACQUIRE) == GPU_CRASH_STOPPED;
    }
    [[noreturn]] void Crash() {
        auto* blk = reinterpret_cast<GpuCrash*>(reinterpret_cast<uint8_t*>(shm) + XSG_GPU_CRASH_OFF);
        GpuCrash c;
        std::memcpy(&c, const_cast<const GpuCrash*>(blk), sizeof c);
        __atomic_store_n(&blk->state, uint32_t(GPU_CRASH_SHOWN), __ATOMIC_SEQ_CST);
        Log("the game stopped (signal %d at vblank %u): the crash screen; report %s", c.sig, c.vblank,
            c.report[0] ? c.report : "none");
#ifdef XSG_GPU_SDL
        Park();
        SetShape();
        pcui::CrashOpen(c);
        for (uint32_t n = 1; !pcui::CrashClosed() && (windowed || n <= 90); ++n) {
            const auto t = std::chrono::steady_clock::now();
            const uint32_t at = c.vblank + n;
            xsginput::BeginFrame(at);
            if (windowed) platform->poll_input();
            else if (SDL_WasInit(SDL_INIT_EVENTS)) {
                SDL_Event e;
                while (SDL_PollEvent(&e)) xsgmenu::Event(e);
            }
            if (windowed && !platform->is_alive) break;
            xsgmenu::Stats st;
            st.windowed = windowed;
            st.target_w = windowed ? platform->w : ui_w;
            st.target_h = windowed ? platform->h : ui_h;
            st.vsyncs = at;
            st.present = PresentName();
            xsgmenu::Frame(at, st);
            Present(ScanoutResult{}, true);
            if (!windowed) dev->next_frame_context();
            if (!shot_path.empty()) WritePngOf(ScanoutResult{}, shot_path, st.target_w, st.target_h, true), shot_path.clear();
            std::this_thread::sleep_until(t + std::chrono::microseconds(16667));
        }
        Log("crash screen: %s", pcui::CrashClosed() ? "closed" : windowed ? "window closed" : "headless, shown");
#endif
        SaveAndEnd("the game stopped");
    }

    void Reply(uint32_t seq) {
        __atomic_store_n(&shm->reply_seq, seq, __ATOMIC_RELEASE);
        Futex(&shm->reply_seq, FUTEX_WAKE, INT32_MAX, nullptr);
    }
};

Renderer* g_r;

void Renderer::InitMenu() {
    g_r = this;
    xsgmenu::Host host;
    host.apply_video = [] {
        g_r->Park();      // (it reads what this sets)
        g_r->ApplyVideo();
        g_r->Unpark();
    };
    host.screenshot = [](const std::string& p) { g_r->shot_path = p; };
    host.quit = [] {
#ifdef XSG_GPU_SDL
        if (g_r->platform) g_r->platform->is_alive = false;   // as the window's close button
        else g_r->SaveAndEnd("quit");
#else
        g_r->SaveAndEnd("quit");
#endif
    };
    auto* settings = reinterpret_cast<GpuSettings*>(reinterpret_cast<uint8_t*>(shm) + XSG_GPU_SETTINGS_OFF);
#ifdef XSG_GPU_SDL
    xsgmenu::Init(dev, platform ? platform->win : nullptr, settings, host);
#else
    xsgmenu::Init(dev, nullptr, settings, host);
#endif
}

}  // namespace

#ifdef _WIN32
#include <tlhelp32.h>
/* A crash in xsg-gpu on Windows ends it with only an exit status in the game's log.
   Log the exception, the module it hit (xsg-gpu.exe or a DLL, with the offset from
   its base, for addr2line on the unstripped build) and the unwound call stack of the
   crashing thread, to stderr (the game's console, or wherever its stderr goes). */
static void CrashModule(uintptr_t a, char* name, size_t n, uintptr_t* base) {
    HMODULE m = nullptr;
    name[0] = 0;
    *base = 0;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(a), &m) && m) {
        *base = reinterpret_cast<uintptr_t>(m);
        char path[MAX_PATH];
        if (GetModuleFileNameA(m, path, sizeof path)) {
            const char* b = std::strrchr(path, '\\');
            std::snprintf(name, n, "%s", b ? b + 1 : path);
        }
    }
}

static void CrashUnwind(CONTEXT c) {
    char mod[128];
    uintptr_t base;
    for (int i = 0; i < 48 && c.Rip; ++i) {
        CrashModule(uintptr_t(c.Rip), mod, sizeof mod, &base);
        std::fprintf(stderr, "[xsg-gpu]   #%d %s+0x%llx\n", i, mod[0] ? mod : "?", (unsigned long long)(c.Rip - base));
        DWORD64 image = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Rip, &image, nullptr);
        if (!fn) {   // leaf function: the return address is at [rsp]
            c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp);
            c.Rsp += 8;
            continue;
        }
        void* handler_data = nullptr;
        DWORD64 frame = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, fn, &c, &handler_data, &frame, nullptr);
    }
}

static LONG CALLBACK OnCrash(EXCEPTION_POINTERS* ep) {
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    static volatile LONG once;
    if (InterlockedExchange(&once, 1)) return EXCEPTION_CONTINUE_SEARCH;
    const CONTEXT* c = ep->ContextRecord;
    char mod[128];
    uintptr_t base;
    CrashModule(uintptr_t(c->Rip), mod, sizeof mod, &base);
    const ULONG_PTR* info = ep->ExceptionRecord->ExceptionInformation;
    const bool av = code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2;
    std::fprintf(stderr, "[xsg-gpu] CRASH exception 0x%08lx at %s+0x%llx (thread %lu)", (unsigned long)code,
                 mod[0] ? mod : "?", (unsigned long long)(c->Rip - base), GetCurrentThreadId());
    if (av)
        std::fprintf(stderr, ", %s of address 0x%llx", info[0] == 1 ? "write" : info[0] == 8 ? "execute" : "read",
                     (unsigned long long)info[1]);
    std::fprintf(stderr, "\n");
    if (code != EXCEPTION_STACK_OVERFLOW) CrashUnwind(*c);
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

int main(int argc, char** argv) {
    if (const int m = xsgmsg::Run(argc, argv); m >= 0) return m;   // the game's words in a box, no renderer
#ifdef _WIN32
    SetUnhandledExceptionFilter(OnCrash);   /* real crashes only, not first-chance exceptions a driver handles */
    /* Bandicam installs an implicit Vulkan layer, VK_LAYER_bandicam_helper (bdcamvk64.dll), that
       loads into every Vulkan app, even with Bandicam closed, and crashes this one at start-up
       (issue #3).  Keep the loader from loading it: by name (loaders from 1.3.234 on; unless the
       player set their own filter), and through the disable_environment variables its manifests
       declare (any loader; the 64-bit and 32-bit manifests name different ones). */
    _putenv("VK_LAYER_bandicam_helper_DEBUG_1=1");
    _putenv("DISABLE_VK_LAYER_bandicam_helper_1=1");
    /* The game (gpu_client.cpp) passes its file mapping as an inherited handle value in argv[1]
       and its pid as --parent=<pid>; it also puts this process in a kill-on-close job object,
       which ends it with the game (Linux: PR_SET_PDEATHSIG). */
    unsigned long long hmap = 0;
    const char* stream = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (!std::strncmp(argv[i], "--stream=", 9)) stream = argv[i] + 9;
        else if (!std::strncmp(argv[i], "--parent=", 9)) g_parent = std::strtoul(argv[i] + 9, nullptr, 0);
        else hmap = std::strtoull(argv[i], nullptr, 0);
    }
    if (g_parent) g_parent_h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(g_parent));
    void* m = hmap ? MapViewOfFile(HANDLE(uintptr_t(hmap)), FILE_MAP_ALL_ACCESS, 0, 0, 0) : nullptr;   // all of it: a recording of 12 is smaller
    if (!m) { Log("mapping of handle %llu failed (xsg-gpu is started by the game)", hmap); return 1; }
    xsg_w32_ipc_init(m, g_parent);
    xsg_w32_prefer_pcores([](const char* msg) { Log("%s", msg); });
    if (stream && *stream) { Log("[debug] stream is not supported on Windows"); stream = nullptr; }
#else
    std::signal(SIGPIPE, SIG_IGN);
    g_parent = getppid();
#ifdef __APPLE__
    xsgmac::EndWithParent(g_parent);
#else
    prctl(PR_SET_PDEATHSIG, SIGTERM);  // the game died: go too
#endif
    int fd = XSG_GPU_FD;
    const char* stream = nullptr;   // the game passes [debug] stream here when xsg-gpu feeds it
    for (int i = 1; i < argc; ++i) {
        if (!std::strncmp(argv[i], "--stream=", 9)) stream = argv[i] + 9;
        else fd = std::atoi(argv[i]);
    }
    void* m = mmap(nullptr, XSG_GPU_SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) { Log("mmap of fd %d failed (run by the game with [renderer] gs = gpu or both)", fd); return 1; }
#endif
    shm = static_cast<GpuShm*>(m);
#ifdef _WIN32
    xsgbye::Start(&shm->bye, 0);
#else
    xsgbye::Start(&shm->bye, long(g_parent));
#endif
    if (shm->magic != XSG_GPU_MAGIC || (shm->version != XSG_GPU_VERSION && shm->version != XSG_GPU_VERSION_NO_ACH)) { Log("bad shm header"); return 1; }
    ring = static_cast<uint8_t*>(m) + XSG_GPU_HDR;
    reply = ring + XSG_GPU_RING;
    xsgaudio::Init(m);
    xsglost::Started(shm->life);

    if (const char* s = stream; s && *s) {
        g_stream = new ::Stream;
        g_stream->path = s;
        std::thread(StreamWriter).detach();
        Log("stream 512x448 rgb24 -> %s", s);
    }

    xsgcfg::Load();   // settings.ini (and the legacy input.ini) before anything reads a setting
    if (!xsgonce::Take(xsgcfg::Path(), xsgcfg::GetBool("debug.headless"), &shm->ready)) return XSG_GPU_RUNNING;   // a second start on the same settings (once.h)
    xsgbye::Mark(xsgcfg::Path(), shm->life == 0);
    if (shm->engine_off) xsgcfg::Hold("renderer.engine", "ps2");   // (gpu_client.cpp Relaunch; the file keeps the player's choice)
    xsgdeck::Start();
    // [renderer] gpu = N: the Nth Vulkan device (Granite reads GRANITE_VULKAN_DEVICE_INDEX), e.g. a
    // laptop's integrated GPU, or a weak one to test against
    if (const char* g = xsgcfg::CStr("renderer.gpu"); g && *g) {
#ifdef _WIN32
        _putenv_s("GRANITE_VULKAN_DEVICE_INDEX", g);
#else
        setenv("GRANITE_VULKAN_DEVICE_INDEX", g, 1);
#endif
        Log("[renderer] gpu = %s", g);
    }
    /* Implicit Vulkan layers that screen recorders, game launchers and overlays install load into
       every Vulkan app and wrap every call this renderer makes (thousands of draws a frame).  On
       Khrone90's PC (#4: XSplit, GOG Galaxy and Steam layers installed) recording a present took
       2.3 ms against 0.1 ms here, and the scene 4-6 ms against 1.4.  The loader (1.3.234 on) skips
       layers by name pattern; the NVIDIA / AMD / Intel driver layers stay.  [renderer]
       vulkan_overlays = 1 keeps them (an overlay or capture tool you want); a VK_LOADER_LAYERS_DISABLE
       of your own wins.  Bandicam's layer is always kept out (it crashed this app at start, #3). */
    if (!std::getenv("VK_LOADER_LAYERS_DISABLE")) {
        std::string dis = "*bandicam*";
        if (!xsgcfg::GetBool("renderer.vulkan_overlays"))
            dis += ",*steam_overlay*,*steam_fossilize*,*Galaxy*,*galaxy*,*XSPLIT*,*xsplit*,*obs*,*OBS*,*RTSS*,*rtss*,"
                   "*overwolf*,*Overwolf*,*discord*,*Discord*,*fraps*,*Fraps*,*Mirillis*,*EOS_overlay*,*eos_overlay*,"
                   "*twitch*,*nvidia_share*,*reshade*,*ReShade*,*MSIAfterburner*,*rivatuner*";
#ifdef _WIN32
        _putenv_s("VK_LOADER_LAYERS_DISABLE", dis.c_str());
#else
        setenv("VK_LOADER_LAYERS_DISABLE", dis.c_str(), 1);
#endif
        Log("[renderer] Vulkan layers from overlays and capture tools %s",
            xsgcfg::GetBool("renderer.vulkan_overlays") ? "allowed (vulkan_overlays = 1)" : "disabled (vulkan_overlays = 0)");
    }
    static Renderer r;
    if (!r.Init()) {
        GpuCrash* c = reinterpret_cast<GpuCrash*>(reinterpret_cast<uint8_t*>(shm) + XSG_GPU_CRASH_OFF);
        if (g_why) snprintf(c->why, sizeof c->why, "%s", g_why);
        __atomic_store_n(&shm->ready, 2u, __ATOMIC_RELEASE);
        Futex(&shm->ready, FUTEX_WAKE, INT32_MAX, nullptr);
        return 1;
    }
    xsgalive::Start(&shm->alive);
    __atomic_store_n(&shm->ready, 1u, __ATOMIC_RELEASE);
    Futex(&shm->ready, FUTEX_WAKE, INT32_MAX, nullptr);

    const uint32_t mask = XSG_GPU_RING - 1;
    uint32_t rpos = shm->rpos, rpos_pub = rpos;
    for (;;) {
        uint32_t wpos = __atomic_load_n(&shm->wpos, __ATOMIC_ACQUIRE);
        if (wpos == rpos) {
            if (rpos_pub != rpos) {   // everything read: say so before sleeping
                rpos_pub = rpos;
                __atomic_store_n(&shm->rpos, rpos, __ATOMIC_SEQ_CST);
                if (__atomic_load_n(&shm->rpos_waiting, __ATOMIC_SEQ_CST)) Futex(&shm->rpos, FUTEX_WAKE, 1, nullptr);
            }
            // Empty: announce, re-check, sleep (100 ms timeout so a dead game is noticed).
            __atomic_store_n(&shm->wpos_waiting, 1u, __ATOMIC_SEQ_CST);
            wpos = __atomic_load_n(&shm->wpos, __ATOMIC_SEQ_CST);
            if (wpos == rpos) {
                timespec ts = {0, 100 * 1000 * 1000};
                if (r.out.on) ts.tv_nsec = long(std::clamp<int64_t>(r.ui_next - xsgrate::Ns(), 0, 100 * 1000 * 1000));
                Futex(&shm->wpos, FUTEX_WAIT, wpos, &ts);
                __atomic_store_n(&shm->wpos_waiting, 0u, __ATOMIC_SEQ_CST);
                if (r.Stopped()) r.Crash();
                if (getppid() != g_parent) r.SaveAndEnd("game went away");
                if (r.out.on && xsgrate::Ns() >= r.ui_next) r.UiTick();
                else if (!r.out.on) r.Idle();
                continue;
            }
            __atomic_store_n(&shm->wpos_waiting, 0u, __ATOMIC_SEQ_CST);
        }
        if (r.out.on && xsgrate::Ns() >= r.ui_next) r.UiTick();
        GpuMsg h;
        std::memcpy(&h, ring + (rpos & mask), sizeof h);
        const uint8_t* payload = ring + ((rpos + 16) & mask);
        uint32_t adv = 16 + h.len;
        const uint64_t prof_t0 = xsgprof::g_on ? xsgprof::Now() : 0;
        if (h.type != GPU_MSG_VSYNC && h.type != GPU_MSG_PAD) r.gs_changes++;   // anything else may change the image
        switch (h.type) {
        case GPU_MSG_PAD: adv = XSG_GPU_RING - (rpos & mask); break;
        case GPU_MSG_GIF: {
            eg::Gif(h.a, payload, h.len);
            const bool fed = !eg::Alone() && r.StartGs();
            if (fed && r.stood_still) {     // what it knows is what was set meanwhile
                const std::vector<uint64_t>& q = eg::Registers();
                r.gs.gif_transfer(2, q.data(), q.size() * 8);
            }
            r.stood_still = !fed;
            if (fed) r.gs.gif_transfer(h.a, payload, h.len);
            xsgglyph::Feed(h.a, payload, h.len);
            r.gif_bytes += h.len;
            break;
        }
        case GPU_MSG_PRIV: {
            uint64_t v;
            std::memcpy(&v, payload, 8);
            r.Priv(h.a, v);
            break;
        }
        case GPU_MSG_VSYNC:
            if (r.Stopped()) r.Crash();   // (a fault on another thread than the one sending these)
            r.Vsync(h.a, h.b), xsglost::Check(h.a);
            break;
        case GPU_MSG_KICKS: eg::Kicks(h.a); break;
        case GPU_MSG_EG: eg::Message(h.a, h.b, payload, h.len); break;
        case GPU_MSG_UI_IMAGE: xsgui::ArtImageSet(h.a, h.b & 0xffff, h.b >> 16, payload, h.len); break;
        case GPU_MSG_UI_FILE: pcui::ArtPage(payload, h.len); break;
        case GPU_MSG_UI_DOC: pcui::UmnPictures(h.a, h.b, payload, h.len); break;
        case GPU_MSG_UI_PRESS: {
            unsigned zw, zh;
            const char* what = reinterpret_cast<const char*>(payload);
            if (std::sscanf(what, "size=%ux%u", &zw, &zh) == 2) r.ui_w = zw, r.ui_h = zh;   // headless: another window
            else if (what[0] >= 'A' && what[0] <= 'Z') xsgmenu::TestNow(what);
            else pcui::PreviewPress(what);
            break;
        }
        case GPU_MSG_THUMB:
            if (!h.b) { r.TakeBackdrop(); break; }
            if (h.b & GPU_THUMB_LATER) { r.Thumb(h.b & 0xffff, h.b >> 16 & 0x7fff, h.a); break; }
            r.Thumb(h.b & 0xffff, h.b >> 16);
            pcui::ScenePicture(reply, h.b & 0xffff, h.b >> 16);
            r.Reply(h.a);
            break;
        case GPU_MSG_UI_SHOT:
            r.ui_shots.emplace_back(reinterpret_cast<const char*>(payload), strnlen(reinterpret_cast<const char*>(payload), h.len));
            break;
        case GPU_MSG_READ_VRAM: {
            if (r.gs_on) {
                r.gs.flush();
                std::memcpy(reply, r.gs.map_vram_read(0, 4u << 20), 4u << 20);
            } else {
                std::memset(reply, 0, 4u << 20);
            }
            r.Reply(h.a);
            break;
        }
        case GPU_MSG_READ_FIFO: {
            uint32_t n = h.b;
            if (n > XSG_GPU_REPLY / 16) n = XSG_GPU_REPLY / 16;
            if (r.gs_on) r.gs.read_transfer_fifo(reply, n);
            else if (!eg::ReadFifo(reply, n)) std::memset(reply, 0, size_t(n) * 16);
            r.Reply(h.a);
            break;
        }
        case GPU_MSG_SETUP: {
            static GpuSetupReq req;
            std::memcpy(&req, payload, std::min<size_t>(sizeof req, h.len));
            r.Setup(req);
            r.Reply(h.a);
            break;
        }
        case GPU_MSG_QUIT:
            Log("quit after %llu vsyncs", (unsigned long long)r.vsyncs);
            r.Park();
            r.dev->wait_idle();
            r.SaveAndEnd("asked by the game");
        default:
            Log("bad message type %u at %u", h.type, rpos);
            xsgbye::Leave(), std::fflush(nullptr), std::_Exit(1);     // (as every other end: the threads ahead still use the device)
        }
        if (xsgprof::g_on) {   // [debug] gpu_prof: one message that stalls the loop
            const double ms = double(xsgprof::Now() - prof_t0) * 1e-6;
            if (ms > 8.0) Log("[prof] slow message type %u (a %u b %u, %u bytes) at vsync %llu: %.1f ms", h.type, h.a, h.b, h.len,
                              (unsigned long long)r.vsyncs, ms);
        }
        rpos += adv;
        /* The read position is published (a locked store, then the waiter check) once per 64 KB of
           GIF / kicks messages, and at once after anything else and before sleeping on an
           empty ring: per message it was ~2 % of this thread.  The game only reads it to wait for
           room in the ring and for its backlog figure. */
        if ((h.type != GPU_MSG_GIF && h.type != GPU_MSG_KICKS) || rpos - rpos_pub >= (64u << 10)) {
            rpos_pub = rpos;
            __atomic_store_n(&shm->rpos, rpos, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&shm->rpos_waiting, __ATOMIC_SEQ_CST)) Futex(&shm->rpos, FUTEX_WAKE, 1, nullptr);
        }
    }
}
