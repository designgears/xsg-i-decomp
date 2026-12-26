/* Temporal edge smoothing: see eg_taa.h. */
#include "eg_taa.h"

#include <cmath>
#include <cstring>

#include "../between.h"
#include "eg_light.h"
#include "eg_room.h"
#include "eg_side.h"
#include "eg_warm.h"

namespace eg::taa {
namespace {

const uint32_t kResolve[] = {
#include "eg_taa.comp.inc"
};

constexpr int kPhases = 8;              /* fractions before they repeat (Halton 2, 3) */

Vulkan::Device* g_dev;
Vulkan::Program* g_resolve;
Vulkan::ImageHandle g_history[2];       /* RGBA16F, what the pictures before made; one read, the other written */
int g_now;                              /* the one written last */
bool g_on;                              /* this picture is drawn aside */
bool g_done;                            /* and was smoothed already (a second Convert smooths the other way) */
uint32_t g_phase;
float g_jitter[2];                      /* our pixels, this picture */
struct {
    bool known = false;                 /* this picture's mapping is known (Saw) */
    bool had = false;                   /* and the last one's */
    bool cut = false;                   /* the camera jumped: nothing of the last picture is of use */
    uint32_t w = 0, h = 0;
    xsgmid::Mat now, last;              /* pixel, depth -> world, row vectors */
    double eye[3] = {}, last_eye[3] = {};
    float back[16];                     /* pixel, depth now -> the last picture's, by columns */
} g_cam;

float Halton(uint32_t i, uint32_t base) {
    float f = 1, r = 0;
    for (; i; i /= base) f /= float(base), r += f * float(i % base);
    return r;
}

/* Where the middle of the picture looks, at a depth, in the world */
void Ray(const xsgmid::Mat& m, uint32_t w, uint32_t h, const double eye[3], double out[3]) {
    double p[2][4];
    for (int k = 0; k < 2; ++k) {
        const double v[4] = {w * 0.5, h * 0.5, k ? 0.9 : 0.5, 1};
        for (int j = 0; j < 4; ++j) {
            p[k][j] = 0;
            for (int c = 0; c < 4; ++c) p[k][j] += v[c] * m.m[c][j];
        }
    }
    double d[3], len = 0;
    for (int j = 0; j < 3; ++j) d[j] = p[0][j] / p[0][3] - eye[j], len += d[j] * d[j];
    len = std::sqrt(len);
    for (int j = 0; j < 3; ++j) out[j] = len > 0 ? d[j] / len : 0;
}

}  // namespace

void Init(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout l;
    l.sets[0].sampled_image_mask = 15;
    l.sets[0].storage_image_mask = 48;
    for (int i = 0; i < 6; ++i) l.sets[0].meta[i].array_size = 1;
    l.push_constant_size = 96;
    g_resolve = dev.request_program(dev.request_shader(kResolve, sizeof kResolve, &l));
    warm::Name(g_resolve, "eg.taa");
}

void Begin(bool on) {
    WantSides(512, on);
    g_on = on, g_done = false;
    g_cam.had = g_cam.known && on;
    if (g_cam.known) g_cam.last = g_cam.now, std::memcpy(g_cam.last_eye, g_cam.eye, sizeof g_cam.eye);
    g_cam.known = false;
    if (!on) {
        g_jitter[0] = g_jitter[1] = 0;
        return;
    }
    const uint32_t i = g_phase++ % kPhases + 1;
    g_jitter[0] = Halton(i, 2) - 0.5f, g_jitter[1] = Halton(i, 3) - 0.5f;
}

void Shift(float sx, float sy, float* target) {
    if (!g_on) return;
    target[0] -= g_jitter[0] / sx, target[1] -= g_jitter[1] / sy;
}

void Saw(const SceneState& s) {
    if (!g_on) return;
    double m[16];
    if (!PixelsToWorld(s, m, g_cam.eye)) return;
    for (int k = 0; k < 16; ++k) g_cam.now.m[k / 4][k % 4] = m[k];
    const bool same = g_cam.w == s.w && g_cam.h == s.h;
    g_cam.w = s.w, g_cam.h = s.h, g_cam.known = true, g_cam.cut = true;
    xsgmid::Mat inv;
    if (!g_cam.had || !same || !xsgmid::Invert(g_cam.last, &inv)) return;
    const xsgmid::Mat back = xsgmid::Mul(g_cam.now, inv);
    for (int k = 0; k < 16; ++k) g_cam.back[k] = float(back.m[k / 4][k % 4]);
    /* a cut: the camera went more than 2 m or turned more than 15 degrees in one picture */
    double a[3], b[3], moved = 0, turn = 0;
    Ray(g_cam.now, s.w, s.h, g_cam.eye, a), Ray(g_cam.last, s.w, s.h, g_cam.last_eye, b);
    for (int k = 0; k < 3; ++k) moved += (g_cam.eye[k] - g_cam.last_eye[k]) * (g_cam.eye[k] - g_cam.last_eye[k]), turn += a[k] * b[k];
    g_cam.cut = !(moved < 4.0 && turn > 0.966);
}

bool Resolve(Vulkan::CommandBuffer& cmd, const Vulkan::Image& to, const Vulkan::Image& from) {
    const Sides* const sides = LastSides();
    if (!g_on || g_done || !sides || !sides->depth) return false;
    const uint32_t w = from.get_width(), h = from.get_height();
    bool fresh = !g_cam.known || g_cam.cut || g_cam.w != w || g_cam.h != h;
    for (auto& img : g_history)
        if (!img || img->get_width() != w || img->get_height() != h) {
            auto ci = Vulkan::ImageCreateInfo::immutable_2d_image(w, h, VK_FORMAT_R16G16B16A16_SFLOAT);
            ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
            ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
            ci.layout = Vulkan::ImageLayout::General;
            img = g_dev->create_image(ci);
            fresh = true;
            if (!img) {                     // (no room on the card: smoothed the other way)
                g_history[0].reset(), g_history[1].reset();
                room::Failed();
                return false;
            }
        }
    const int read = g_now, write = g_now ^ 1;
    struct { float back[16]; int32_t size[4]; float jitter[4]; } pc = {};
    std::memcpy(pc.back, g_cam.back, sizeof pc.back);
    pc.size[0] = int32_t(w), pc.size[1] = int32_t(h), pc.size[2] = int32_t(sides->margin);
    pc.size[3] = (fresh ? 1 : 0) | (sides->motion ? 2 : 0);
    pc.jitter[0] = g_jitter[0], pc.jitter[1] = g_jitter[1];
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    cmd.set_program(g_resolve);
    const auto Near = Vulkan::StockSampler::NearestClamp;
    cmd.set_texture(0, 0, from.get_view(), Near);
    cmd.set_texture(0, 1, g_history[read]->get_view(), Vulkan::StockSampler::LinearClamp);
    cmd.set_texture(0, 2, sides->depth->get_view(), Near);
    cmd.set_texture(0, 3, (sides->motion ? sides->motion : sides->depth)->get_view(), Near);
    cmd.set_storage_texture(0, 4, to.get_view());
    cmd.set_storage_texture(0, 5, g_history[write]->get_view());
    cmd.push_constants(&pc, 0, sizeof pc);
    cmd.dispatch((w + 7) / 8, (h + 7) / 8, 1);
    cmd.barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    g_now = write, g_done = true;
    return true;
}

}  // namespace eg::taa
