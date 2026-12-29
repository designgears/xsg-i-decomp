/*
 * [renderer] shadows: the game's own marks under the figures (act_2.c, act_3.c, nml_model_set.c) go only where the engine casts a shadow.
 * Whom it saw and cast none for (GpuMouse.marks, eg_light.cpp FindCasters) keeps it as in the original: the see-through Gnosis on the
 * Woglinde (cf0381, drawn glowing, which casts nothing), those past the most it casts.  Who is camouflaged (Ziggy, 1100) has neither.
 */
#include <cstdint>
#include <cstring>

#include "gpu_ipc.h"

extern "C" {
extern volatile unsigned xsg_frame;
void* xsg_gpu_shm_base(void);                   // gpu_client.cpp
int xsg_native_real_shadows(void);              // gs_bridge.cpp
int xsg_mouse_actor_index(const void* actor);   // mouse.cpp
int xsg_mouse_model_tag(int slot);
}

namespace {
constexpr unsigned kHold = 30;      /* vblanks the engine's word holds: a figure going from one class of draw to another does not blink */
constexpr std::size_t kParent = 0x8fc;          /* an actor's (src/main/act_2.h) */
std::uint32_t g_kept[256];          /* by object id (actor + 1, or a hook's 65..255): xsg_frame + 1 when the engine last left its mark, 0 never */

std::uint32_t g_camo[256];          /* ... when it was last drawn camouflaged */

/* The engine saw it lately and cast no shadow for it.  Models of nobody's it casts by where they stand: which of them, the game cannot tell. */
bool Kept(unsigned id) {
    if (id < 1 || id > 255 || (g_camo[id] && xsg_frame + 1 - g_camo[id] < kHold)) return false;
    if (void* const base = xsg_gpu_shm_base()) {
        const GpuMouse* const m = reinterpret_cast<const GpuMouse*>(static_cast<const std::uint8_t*>(base) + XSG_GPU_MOUSE_OFF);
        if (__atomic_load_n(&m->marks[id >> 5], __ATOMIC_RELAXED) >> (id & 31) & 1) g_kept[id] = xsg_frame + 1;
    }
    return g_kept[id] && xsg_frame + 1 - g_kept[id] < kHold;
}
}  // namespace

namespace {
/* The engine knows an actor's figure by its top parent (act_2.c's tags) */
unsigned IdOf(const void* a) {
    const unsigned char* top = static_cast<const unsigned char*>(a);
    for (int n = 0; top && n < 8; ++n) {
        const unsigned char* up;
        std::memcpy(&up, top + kParent, sizeof up);
        if (!up) break;
        top = up;
    }
    return unsigned(xsg_mouse_actor_index(top) + 1);
}
}  // namespace

/* near_dir.c ACT_filterStealth: this one is drawn camouflaged */
extern "C" void xsg_eg_camo(const void* a) {
    if (const unsigned id = IdOf(a); id >= 1 && id <= 255) g_camo[id] = xsg_frame + 1;
}

/* act_2.c, act_3.c ACT_DrawShadow: 1, the game draws this actor's mark */
extern "C" int xsg_eg_mark_actor(const void* a) { return !xsg_native_real_shadows() || Kept(IdOf(a)); }

/* nml_model_set.c: the same of a model's (layout: its slot at 0x25c) */
extern "C" int xsg_eg_mark_model(const void* layout) {
    if (!xsg_native_real_shadows()) return 1;
    int slot;
    std::memcpy(&slot, static_cast<const unsigned char*>(layout) + 0x25c, sizeof slot);
    return Kept(unsigned(xsg_mouse_model_tag(slot)));
}
