/* xsg-gpu: the game's audio, played through SDL3 (audio.h, gpu_ipc.h GpuAudio).
 *
 * The game's sound driver renders the SPU2 mix into a shared ring and steers how much
 * it renders by the ring's fill (iop_sound.c); this side opens an SDL3 playback stream
 * (PipeWire / PulseAudio / ALSA, whatever SDL picks) and pulls from the ring in SDL's
 * own audio thread, at the device's pace: the render loop can stall without the sound
 * stalling.  When the game itself stalls long enough for the ring to run dry, the last
 * sample decays to silence (~1 ms) instead of a hard cut, and the sound ramps back in
 * over 2 ms when it returns.
 *
 * [audio] device names the device (empty: the system's default, which SDL follows when it changes).  While the named
 * one is not there (unplugged, or not yet found) the default plays, and the stream goes back to it once it is listed
 * again; [audio] latency sizes the device's buffer.  Both apply at once: the stream is opened anew. */
#include "audio.h"

#include "gpu_ipc.h"
#include "menu/cfg.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifdef XSG_GPU_SDL
#include <SDL3/SDL.h>
#endif

namespace xsgaudio {
namespace {
GpuAudio* g_ring;
std::vector<std::string> g_names;   // the playback devices, by name
unsigned g_names_v;
#ifdef XSG_GPU_SDL
SDL_AudioStream* g_stream;
bool g_init;              // SDL's audio is up (or failed for good: g_try_at UINT64_MAX)
uint64_t g_try_at;        // no device: one may be plugged in later
uint64_t g_look_at;       // the next look at the devices while one plays
unsigned g_cfg_seen;
std::string g_want, g_latency;   // [audio] device and latency the stream was opened with
bool g_on_default;        // playing on the default (asked for, or the named device is not there)

// device-thread state
float g_hold[2];          // the last sample played (decays while starved)
int g_ramp;               // frames of fade-in left after a gap
bool g_starved;
constexpr int kRamp = 96; // 2 ms

void Pull(void*, SDL_AudioStream* stream, int additional, int) {
    if (additional <= 0) return;
    const uint32_t want = uint32_t(additional) / 4;
    static std::vector<int16_t> buf;
    buf.resize(size_t(want) * 2);
    const uint32_t r = g_ring->rpos, w = __atomic_load_n(&g_ring->wpos, __ATOMIC_ACQUIRE);
    const uint32_t have = std::min(want, w - r);
    for (uint32_t i = 0; i < have;) {
        const uint32_t at = (r + i) & (XSG_GPU_AUDIO_FRAMES - 1), k = std::min(have - i, XSG_GPU_AUDIO_FRAMES - at);
        std::memcpy(buf.data() + size_t(i) * 2, const_cast<const int16_t*>(g_ring->pcm) + size_t(at) * 2, size_t(k) * 4);
        i += k;
    }
    __atomic_store_n(&g_ring->rpos, r + have, __ATOMIC_RELEASE);
    if (have && g_starved) { g_starved = false; g_ramp = kRamp; }
    for (uint32_t i = 0; i < have && g_ramp > 0; ++i, --g_ramp) {   // back from a gap: fade in
        const float g = float(kRamp - g_ramp) / kRamp;
        buf[2 * i] = int16_t(buf[2 * i] * g);
        buf[2 * i + 1] = int16_t(buf[2 * i + 1] * g);
    }
    if (have) { g_hold[0] = buf[2 * (have - 1)]; g_hold[1] = buf[2 * (have - 1) + 1]; }
    if (have < want) {   // starved: the last sample decays to silence
        if (!g_starved) { g_starved = true; g_ring->underruns = g_ring->underruns + 1; }
        for (uint32_t i = have; i < want; ++i) {
            g_hold[0] *= 0.98f;
            g_hold[1] *= 0.98f;
            buf[2 * i] = int16_t(g_hold[0]);
            buf[2 * i + 1] = int16_t(g_hold[1]);
        }
    }
    const uint64_t played = (uint64_t(g_ring->played_hi) << 32 | g_ring->played_lo) + want;
    g_ring->played_lo = uint32_t(played);
    g_ring->played_hi = uint32_t(played >> 32);
    SDL_PutAudioStreamData(stream, buf.data(), int(want * 4));
}

/* The devices SDL lists now (this thread: only a look at the list SDL keeps); the one named, 0 if it is not there. */
SDL_AudioDeviceID Look(const std::string& name) {
    int n = 0;
    SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&n), found = 0;
    std::vector<std::string> names;
    for (int i = 0; i < n; ++i) {
        const char* d = SDL_GetAudioDeviceName(ids[i]);
        if (!d) continue;
        names.emplace_back(d);
        if (!found && !name.empty() && name == d) found = ids[i];
    }
    SDL_free(ids);
    if (names != g_names) g_names = std::move(names), ++g_names_v;
    return found;
}

void Close(const char* why) {
    const char* name = SDL_GetAudioDeviceName(SDL_GetAudioStreamDevice(g_stream));
    std::fprintf(stderr, "[audio] closing \"%s\": %s\n", name ? name : "?", why);
    SDL_DestroyAudioStream(g_stream);
    g_stream = nullptr;
    g_try_at = 0;
}
#endif
}  // namespace

void Init(void* shm_base) {
    g_ring = reinterpret_cast<GpuAudio*>(static_cast<uint8_t*>(shm_base) + XSG_GPU_AUDIO_OFF);
}

void Poll() {
#ifdef XSG_GPU_SDL
    if (!g_ring || !__atomic_load_n(&g_ring->on, __ATOMIC_ACQUIRE)) return;
    const uint64_t now = SDL_GetTicks();
    if (g_stream) {
        if (const unsigned v = xsgcfg::Version(); v != g_cfg_seen) {   // another device or buffer: at once
            g_cfg_seen = v;
            if (xsgcfg::Get("audio.device") != g_want || xsgcfg::Get("audio.latency") != g_latency) Close("the settings changed");
        }
        if (g_stream && now >= g_look_at) {
            g_look_at = now + 1000;
            // the named device went away (SDL does not move such a stream), or is back while the default plays
            if (!g_want.empty() && (Look(g_want) != 0) == g_on_default) Close(g_on_default ? "the chosen device is back" : "the device is gone");
        }
        if (g_stream) return;
    }
    if (now < g_try_at) return;
    const bool first = !g_init;
    g_try_at = now + 3000;
    if (first) {
        g_init = true;
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            std::fprintf(stderr, "[audio] SDL audio: %s (no sound)\n", SDL_GetError());
            g_try_at = UINT64_MAX;
            return;
        }
    }
    g_cfg_seen = xsgcfg::Version();
    g_want = xsgcfg::Get("audio.device");
    g_latency = xsgcfg::Get("audio.latency");
    const SDL_AudioDeviceID named = Look(g_want);
    if (!first && g_names.empty()) return;
    // a short device buffer: the ring in front of it already absorbs the game's jitter (the game queues 20, 40 or 80 ms)
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, g_latency == "low" ? "256" : g_latency == "high" ? "1024" : "512");
    const SDL_AudioSpec spec = {SDL_AUDIO_S16LE, 2, int(g_ring->rate ? g_ring->rate : 48000)};
    g_on_default = !named;
    g_stream = SDL_OpenAudioDeviceStream(named ? named : SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Pull, nullptr);
    if (!g_stream) {
        if (first) std::fprintf(stderr, "[audio] SDL_OpenAudioDeviceStream: %s (no sound until there is a device)\n", SDL_GetError());
        return;
    }
    g_look_at = now + 1000;
    // start from what is queued now, not from a ring filled while no device was open
    __atomic_store_n(&g_ring->rpos, __atomic_load_n(&g_ring->wpos, __ATOMIC_ACQUIRE), __ATOMIC_RELEASE);
    g_starved = false, g_ramp = kRamp;   // (from silence: fade in)
    SDL_ResumeAudioStreamDevice(g_stream);
    std::fprintf(stderr, "[audio] SDL3 playback on \"%s\" (%s), %d Hz stereo, %s latency%s\n",
                 SDL_GetAudioDeviceName(SDL_GetAudioStreamDevice(g_stream)) ?: "default", SDL_GetCurrentAudioDriver() ?: "?",
                 spec.freq, g_latency.empty() ? "normal" : g_latency.c_str(),
                 !g_want.empty() && !named ? (" (\"" + g_want + "\" is not there: the default)").c_str() : "");
#endif
}

const std::vector<std::string>& Devices() { return g_names; }
unsigned DevicesVersion() { return g_names_v; }

uint32_t Underruns() { return g_ring ? g_ring->underruns : 0; }

}  // namespace xsgaudio
