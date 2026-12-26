/*
 * The UI's host in xsg-gpu (port/docs/MENU.md): what xsg_gpu.cpp calls once per vsync and per window event, and
 * what the system screen (pcui/page_system.cpp) asks of the port itself.
 *
 * The keys that are the port's own: F1 or Esc (View on a gamepad) the system screen, Tab fast-forward, F5 / F9 the
 * quicksave, F10 the performance figures, F12 a screenshot; F11 is the window's (xsg_gpu.cpp).  Settings live in
 * menu/cfg.h (settings.ini); the ones the game process applies (speed, sound, standing still) go through
 * GpuSettings in shared memory (gpu_ipc.h).
 *
 * Test hook: [debug] menu_test_set = <vsync>:<key>=<value>[,...][;...] sets settings at given vsyncs without input
 * (SAVE=1 writes settings.ini, OPEN=0|1 the system screen, AWAY=0|1 the window in the background, SHOT=path,
 * RESTART=1, SETUP_DROP=path,
 * SETUP=continue|quit|choose, MOVE / CLICK / PRESS / RELEASE=x/y[/button], WHEEL=n).
 */
#ifndef XSG_MENU_H
#define XSG_MENU_H

#include <cstdint>
#include <memory>
#include <string>

#include "gpu_ipc.h"

#ifdef XSG_GPU_SDL
union SDL_Event;
struct SDL_Window;
#endif
namespace Vulkan { class Device; class CommandBuffer; }

namespace xsgmenu {

/* What the performance figures show; filled by xsg_gpu.cpp before Frame(). */
struct Stats {
    uint32_t target_w = 0, target_h = 0;   // the swapchain, or without a window [debug] ui_size
    uint32_t image_w = 0, image_h = 0;     // the game image presented (source rectangle)
    uint32_t scan_w = 0, scan_h = 0;       // the paraLLEl-GS scanout
    const char* present = "";              // present mode in use
    uint32_t ring_used = 0, ring_size = 0;
    uint64_t vsyncs = 0;
    bool engine_on = false;                // the new engine draws (else paraLLEl-GS alone)
    bool windowed = false;
    bool own_rate = false;                 // [display] frame_rate: Presented() counts, and Frame() is called more often than once per vsync
    float game_rate = 0;                   // ... and then the game's pictures per second
    float game_x = 0, game_y = 0, game_w = 0, game_h = 0;   // the game image on screen (last present)
};

struct Host {
    void (*apply_video)() = nullptr;                    // a display setting changed (outside a frame)
    void (*screenshot)(const std::string& path) = nullptr;   // a PNG of the next game frame
    void (*quit)() = nullptr;
};

#ifdef XSG_GPU_SDL
void Init(Vulkan::Device* dev, SDL_Window* win, GpuSettings* shared, const Host& host);
/* Every SDL event first; true when the UI consumed it. */
bool Event(const SDL_Event& e);
#else
void Init(Vulkan::Device* dev, void* win, GpuSettings* shared, const Host& host);
#endif
/* Once per vsync at least, before presenting: input, settings, layout. */
void Frame(uint32_t vsync, const Stats& s);
/* This frame has something to draw. */
bool Visible();
/* A hash of what this frame draws (0: nothing): the same value as the last frame's means the
   UI looks the same, so a repeated game image need not be presented again. */
uint64_t UiHash();
/* Inside a render pass on the target Frame() laid out for. */
void Draw(Vulkan::CommandBuffer& cmd, uint32_t w, uint32_t h);
/* [display] frame_rate, where another thread presents.  Take: what Frame() laid out, to keep (null: nothing); Presented: that
   thread got a picture to the window. */
struct Drawn;
std::shared_ptr<const Drawn> Take();
uint64_t UiHash(const Drawn* d);
void Draw(Vulkan::CommandBuffer& cmd, const Drawn& d, uint32_t w, uint32_t h);
void Presented();

/* For the system screen */
bool RestartPending();         // a setting that is only read at the start has changed
void Restart();
void Quit();                   // as the window's close button
void TestNow(const char* set);  // "KEY=VALUE" of [debug] menu_test, in the next frame (the agent's "u")
std::string Screenshot();      // the game's picture without any UI; the file it goes to
/* A warning in a line over whatever is on the screen, from any thread: put up at the next frame (the new engine's, eg_room.cpp).
   msg is marked N_: translated as it is put up */
void Say(const char* msg);
std::string Version();
std::string GpuName();

/* First-run setup screen (port/docs/SETUP.md, GPU_MSG_SETUP): Frame() draws it instead of
   anything else until SetupResult() returns 1 (Continue: *path is validated and saved as
   [game] iso) or -1 (Quit).  reason: the XSG_ISO_* code the game found for `tried`. */
void SetupBegin(int reason, const std::string& tried, const std::string& search_dir);
int SetupResult(std::string* path);

}  // namespace xsgmenu

#endif
