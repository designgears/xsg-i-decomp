/* The new engine on a graphics card whose memory is full: see eg_room.h */
#include "eg_room.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>

#include "../menu/cfg.h"
#include "../menu/menu.h"
#include "device.hpp"
#include "eg.h"
#include "eg_frame.h"
#include "eg_picture.h"
#include "xsg_lang.h"

namespace Vulkan { extern std::atomic<unsigned> xsg_card_failures; }        // (Granite's allocator, as port/gpu/CMakeLists.txt patches it)

namespace eg::room {
namespace {

std::atomic<uint32_t> g_failed{0};
uint32_t g_picture = 0;

enum Step { kLetGo, kScale, kTextures, kEffects, kScaleMore, kSteps };
int g_step = kLetGo;
double g_next = 0;                  /* when the next step may come (seconds) */
double g_lowered_at = -1;           /* the last step that turned something down */
uint32_t g_full = 0;                /* readings in a row with the card all but full */
bool g_let_go = false, g_scale = false, g_textures = false, g_effects = false, g_told = false;

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

/* the render scale in percent, 0 for exact (448 lines times a number: not turned down here) */
int Percent() {
    const std::string r = xsgcfg::Get("renderer.resolution");
    return r == "exact" ? 0 : r == "auto" ? 200 : std::atoi(r.c_str());
}

/* Turns KEY down to VALUE for this run if it is above it (MORE: whether a value is above) */
bool Lower(const char* key, const char* value, bool more) {
    if (!more) return false;
    std::fprintf(stderr, "[engine] the card's memory is full: %s = %s for this run\n", key, value);
    xsgcfg::Lower(key, value);
    return true;
}

bool Take(int step) {
    switch (step) {
    case kScale: return g_scale = Lower("renderer.resolution", "100", Percent() > 100) || g_scale;
    case kTextures: {
        bool any = Lower("renderer.textures", "original", xsgcfg::Get("renderer.textures") == "enhanced");
        any = Lower("renderer.sky", "original", xsgcfg::Get("renderer.sky") != "original") || any;
        return g_textures = any || g_textures;
    }
    case kEffects: {
        bool any = false;
        for (const char* k : {"renderer.shadows", "renderer.ao", "renderer.bounce_light", "renderer.rim_light", "renderer.glow", "renderer.sharpen", "renderer.soft_particles",
                              "renderer.reflections", "renderer.haze", "renderer.surface_detail", "renderer.depth_of_field", "renderer.color_grade",
                              "renderer.character_light", "renderer.character_shine", "renderer.relief", "renderer.effect_light", "renderer.light_beams", "renderer.distance_blur"})
            any = Lower(k, "0", xsgcfg::GetInt(k) > 0) || any;
        any = Lower("renderer.antialiasing", "1", xsgcfg::GetInt("renderer.antialiasing") > 1) || any;
        return g_effects = any || g_effects;
    }
    case kScaleMore: return g_scale = Lower("renderer.resolution", "50", Percent() > 50) || g_scale;
    }
    return false;
}

/* Once, when the steps have stopped: what was turned down, in a whole sentence */
void Tell() {
    static const char* const kSay[8] = {
        nullptr,
        N_("The graphics card's memory is full, so the render scale was lowered for this session."),
        N_("The graphics card's memory is full, so the original textures are used for this session."),
        N_("The graphics card's memory is full, so the render scale was lowered and the original textures are used for this session."),
        N_("The graphics card's memory is full, so shadows, glow and the other effects were turned off for this session."),
        N_("The graphics card's memory is full, so the render scale was lowered and the effects were turned off for this session."),
        N_("The graphics card's memory is full, so the original textures are used and the effects were turned off for this session."),
        N_("The graphics card's memory is full, so the render scale, the textures and the effects were turned down for this session."),
    };
    const int which = (g_scale ? 1 : 0) | (g_textures ? 2 : 0) | (g_effects ? 4 : 0);
    if (!kSay[which]) return;
    std::fprintf(stderr, "[engine] said: %s\n", kSay[which]);
    xsgmenu::Say(kSay[which]);
    g_told = true;
}

}  // namespace

void Failed() { g_failed.fetch_add(1, std::memory_order_relaxed); }
uint32_t Picture() { return g_picture; }
uint32_t Wait(uint32_t tries) { return 60u << std::min(tries, 4u); }     // 1 s at 60 pictures a second, then 2, 4, 8, 16

void Check(Vulkan::Device& dev) {
    ++g_picture;
    const uint32_t failed = g_failed.exchange(0, std::memory_order_relaxed) + Vulkan::xsg_card_failures.exchange(0, std::memory_order_relaxed);
    /* On a discrete card a budget gone over is paging, a crawl; a chip in the processor shares the computer's memory, whose heap the driver fills
       and empties as it likes: there only what failed counts */
    static const bool discrete = dev.get_gpu_properties().deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    if (discrete && g_picture % 60 == 0) {
        const picture::Card c = picture::Memory();
        g_full = c.budget && c.used + c.budget / 32 > c.budget ? g_full + 1 : 0;
    }
    const double now = Now();
    if ((failed || g_full >= 2) && now >= g_next) {
        g_next = now + 3;
        picture::LetGo();
        const size_t gone = LetGoImages(g_picture > 120 ? g_picture - 120 : 0);       // (drawn in the last two seconds: kept)
        std::fprintf(stderr, "[engine] the card's memory is full (%u failed): let go of the targets kept for reuse and %zu textures not drawn lately\n", failed, gone);
        if (!g_let_go) g_let_go = true;     // (the first time only that)
        else while (g_step + 1 < kSteps) {
            if (Take(++g_step)) {
                g_lowered_at = now;
                g_told = false;
                break;
            }
        }
        g_full = 0;
    }
    if (g_lowered_at >= 0 && !g_told && now > g_lowered_at + 6) Tell();
}

}  // namespace eg::room
