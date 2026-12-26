/* Photo mode: see eg_photo.h. */
#include "eg_photo.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "../../runtime/gpu_ipc.h"
#include "../eye.h"
#include "../between.h"
#include "device.hpp"
#include "eg_picture.h"
#include "eg_side.h"
#include "eg_warm.h"
#include "eg_time.h"

namespace eg::photo {
namespace {

const uint32_t kGrade[] = {
#include "eg_photo.comp.inc"
};
const uint32_t kGradeHdr[] = {
#include "eg_photo_hdr.comp.inc"
};

using xsgmid::Mat;
constexpr double kReach = 25;          // metres the camera may go from the game's: past it there is seldom anything the game sent
constexpr double kZoomMin = 0.3, kZoomMax = 6;
constexpr uint32_t kSides = 16;        // eg_side.h WantSides: the depth, for the depth of field

Vulkan::Device* g_dev;
Vulkan::Program *g_prog, *g_prog_hdr;
const GpuSettings* g_set;

/* What the interface asks for (its thread) */
std::mutex g_lock;
bool g_up;
StepRef g_ready;                       // the last step with a scene
bool g_newest;                         // ... and it is the newest
Mat g_cam;                             // camera -> world
double g_sign[3] = {1, 1, 1};          // its rows times these: to the picture's right, down it, into it
double g_zoom = 1, g_world_up[3] = {0, 1, 0};
bool g_placed, g_free;
Grade g_grade;
bool g_hide;
int g_big = 1, g_made = 0;
uint64_t g_change = 1;

/* What is drawn (eg_scene.cpp's lock) */
StepRef g_step;
std::unique_ptr<Way> g_way;
Mat g_main;                            // the game's camera in it
xsgmid::View g_lens;                   // ... and its lens (g_lock: Reset places the camera from it)
uint64_t g_drawn;
unsigned g_version;
Vulkan::ImageHandle g_image;

bool Same(const Grade& a, const Grade& b) {
    return a.exposure == b.exposure && a.contrast == b.contrast && a.saturation == b.saturation && a.vignette == b.vignette && a.look == b.look &&
           a.focus == b.focus && a.aperture == b.aperture;
}
bool Plain(const Grade& g) { return g.exposure == 0 && g.contrast == 1 && g.saturation == 1 && g.vignette == 0 && g.look == 0; }

double Dot(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void Norm(double* a) {
    const double n = std::sqrt(Dot(a, a));
    if (n > 1e-12) a[0] /= n, a[1] /= n, a[2] /= n;
}
void Cross(const double* a, const double* b, double* out) {
    out[0] = a[1] * b[2] - a[2] * b[1], out[1] = a[2] * b[0] - a[0] * b[2], out[2] = a[0] * b[1] - a[1] * b[0];
}
/* v turned about the unit axis k by a (Rodrigues) */
void Turn(double* v, const double* k, double a) {
    const double c = std::cos(a), s = std::sin(a), d = Dot(k, v) * (1 - c);
    const double x[3] = {k[1] * v[2] - k[2] * v[1], k[2] * v[0] - k[0] * v[2], k[0] * v[1] - k[1] * v[0]};
    for (int i = 0; i < 3; ++i) v[i] = v[i] * c + x[i] * s + k[i] * d;
}
/* The axes square and of length 1 again, keeping where it looks.  The camera's rows: x across, y down the picture, z where it looks. */
void Square(Mat& m) {
    double* x = m.m[0];
    double* y = m.m[1];
    double* z = m.m[2];
    Norm(z);
    const double d = Dot(y, z);
    for (int i = 0; i < 3; ++i) y[i] -= z[i] * d;
    Norm(y);
    double cross[3];
    Cross(y, z, cross);
    const double side = Dot(cross, x) < 0 ? -1 : 1;        // (keep the hand the game's camera has)
    for (int i = 0; i < 3; ++i) x[i] = cross[i] * side;
}
/* The camera's rows as the picture has them: to its right, down it, into it (the game's lens turns some of them round) */
void Axes(const Mat& m, double* right, double* down, double* in) {
    for (int i = 0; i < 3; ++i) right[i] = m.m[0][i] * g_sign[0], down[i] = m.m[1][i] * g_sign[1], in[i] = m.m[2][i] * g_sign[2];
    Norm(right), Norm(down), Norm(in);
}
/* The roll: how far the picture's down is turned from the world's, about where it looks; > 0: its right side lower (as Steer's) */
double RollOf(const Mat& m) {
    double right[3], down[3], in[3];
    Axes(m, right, down, in);
    double level[3] = {-g_world_up[0], -g_world_up[1], -g_world_up[2]};
    const double d = Dot(level, in);
    for (int i = 0; i < 3; ++i) level[i] -= in[i] * d;
    Norm(level);
    return std::atan2(Dot(level, right), Dot(level, down));
}
/* Which way a turn by a positive angle about k takes `from`: +1 towards `to`.  The game's cameras are not all of one hand. */
double Toward(const double* k, const double* from, const double* to) {
    double c[3];
    Cross(k, from, c);
    return Dot(c, to) < 0 ? -1 : 1;
}

void Place() {
    const xsgmid::View& v = g_lens;
    g_cam = g_main;
    // a point to the camera's right is further right in the picture when fx is positive, one along its y higher when fy is (the clip's y
    // is up); w = s z is positive in front of it
    g_sign[0] = v.fx < 0 ? -1 : 1, g_sign[1] = v.fy < 0 ? 1 : -1, g_sign[2] = v.s < 0 ? -1 : 1;
    // the world's up: whichever way of its vertical axis the picture's top is
    g_world_up[0] = g_world_up[2] = 0, g_world_up[1] = g_main.m[1][1] * g_sign[1] > 0 ? -1 : 1;
    g_zoom = 1;
    ++g_change;
}

/* The grading and the depth of field over a finished picture; the same picture when there is nothing to do */
Vulkan::ImageHandle Post(Vulkan::ImageHandle img, const Grade& g, const Way* way) {
    const Sides* const sides = g.aperture > 0 && way ? LastSides() : nullptr;
    if (!img || (Plain(g) && !sides)) return img;
    const bool hdr = img->get_format() == VK_FORMAT_R16G16B16A16_SFLOAT;
    auto ci = Vulkan::ImageCreateInfo::render_target(img->get_width(), img->get_height(), img->get_format());
    ci.usage |= VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
    ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    ci.layout = Vulkan::ImageLayout::General;
    auto out = g_dev->create_image(ci);
    if (!out) return img;                       // (no room on the card: the picture as it is)
    struct { float lens[4], tone[4]; int32_t depth_at[4]; float blur[4]; } pc = {};
    if (sides) {
        const xsgmid::View& v = way->Main();
        const EgCamera& c = way->MainCamera();
        // as eg_light_ao.cpp Lens: depth * 2^24 = offset.z + (za + zb / z) / s * scale.z
        pc.lens[0] = float(v.zb), pc.lens[1] = float(v.s / c.scale[2] * 16777216.0), pc.lens[2] = float(-c.offset[2] / c.scale[2] * v.s - v.za);
        pc.depth_at[0] = int32_t(sides->depth->get_width() - 2 * sides->margin), pc.depth_at[1] = int32_t(sides->depth->get_height() - 2 * sides->margin);
        pc.depth_at[2] = int32_t(sides->margin);
        pc.blur[0] = g.aperture * 0.018f * float(img->get_height());
    }
    pc.lens[3] = g.focus;
    pc.tone[0] = std::exp2(g.exposure), pc.tone[1] = g.contrast, pc.tone[2] = g.saturation, pc.tone[3] = g.vignette;
    pc.depth_at[3] = g.look;
    auto cmd = g_dev->request_command_buffer();
    constexpr VkPipelineStageFlags2 kAll = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    constexpr VkAccessFlags2 kRw = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    cmd->image_barrier(*out, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0, kAll, kRw);
    cmd->barrier(kAll, kRw, kAll, kRw);
    cmd->set_program(hdr ? g_prog_hdr : g_prog);
    cmd->set_texture(0, 0, img->get_view(), Vulkan::StockSampler::LinearClamp);
    cmd->set_texture(0, 1, (sides ? sides->depth : img)->get_view(), Vulkan::StockSampler::NearestClamp);
    cmd->set_storage_texture(0, 2, out->get_view());
    cmd->push_constants(&pc, 0, sizeof pc);
    cmd->dispatch((out->get_width() + 7) / 8, (out->get_height() + 7) / 8, 1);
    cmd->barrier(kAll, kRw, kAll, kRw);
    g_dev->submit(cmd);
    return out;
}

}  // namespace

/* ---- the interface's */
bool Ready(bool before) {
    std::lock_guard<std::mutex> l(g_lock);
    return g_ready && (g_newest || before);
}
void Open(bool on) {
    std::lock_guard<std::mutex> l(g_lock);
    if (on == g_up) return;
    g_up = on, g_placed = false, g_hide = false, g_grade = {}, g_big = 1, g_made = 0;
    ++g_change;
    WantSides(kSides, false);
}
bool Up() {
    std::lock_guard<std::mutex> l(g_lock);
    return g_up;
}
bool Free() {
    std::lock_guard<std::mutex> l(g_lock);
    return g_free;
}
void Move(const Steer& s) {
    std::lock_guard<std::mutex> l(g_lock);
    if (!g_placed || !g_free) return;
    Mat m = g_cam;
    double right[3], down[3], in[3];
    Axes(m, right, down, in);
    if (s.yaw) {
        const double a = s.yaw * Toward(g_world_up, in, right);
        for (int r = 0; r < 3; ++r) Turn(m.m[r], g_world_up, a);
        Axes(m, right, down, in);
    }
    if (s.pitch) {
        const double a = s.pitch * Toward(right, in, down);
        Mat t = m;
        Turn(t.m[1], right, a), Turn(t.m[2], right, a);
        // not over the top: a camera that looks straight up or down has no up of its own
        if (std::fabs(Dot(t.m[2], g_world_up)) < 0.985 || std::fabs(Dot(t.m[2], g_world_up)) < std::fabs(Dot(m.m[2], g_world_up))) m = t;
    }
    Axes(m, right, down, in);
    if (s.roll) {
        const double a = s.roll * Toward(in, right, down);
        Turn(m.m[0], in, a), Turn(m.m[1], in, a);
    }
    Square(m);
    Axes(m, right, down, in);
    double at[3];
    for (int i = 0; i < 3; ++i) at[i] = m.m[3][i] + right[i] * s.right - down[i] * s.up + in[i] * s.forward + g_world_up[i] * s.rise;
    double away[3] = {at[0] - g_main.m[3][0], at[1] - g_main.m[3][1], at[2] - g_main.m[3][2]};
    if (const double far = std::sqrt(Dot(away, away)); far > kReach)
        for (int i = 0; i < 3; ++i) at[i] = g_main.m[3][i] + away[i] * kReach / far;
    std::copy_n(at, 3, m.m[3]);
    g_cam = m;
    if (s.zoom != 1) g_zoom = std::clamp(g_zoom * double(s.zoom), kZoomMin, kZoomMax);
    ++g_change;
}
void Reset() {
    std::lock_guard<std::mutex> l(g_lock);
    if (g_placed && g_free) Place();
}
void Set(const Grade& g) {
    std::lock_guard<std::mutex> l(g_lock);
    if (Same(g, g_grade)) return;
    g_grade = g;
    WantSides(kSides, g.aperture > 0);
    ++g_change;
}
Grade Graded() {
    std::lock_guard<std::mutex> l(g_lock);
    return g_grade;
}
float Zoom() {
    std::lock_guard<std::mutex> l(g_lock);
    return float(g_zoom);
}
float Roll() {
    std::lock_guard<std::mutex> l(g_lock);
    return g_placed ? float(RollOf(g_cam)) : 0.0f;
}
void SetZoom(float z) {
    std::lock_guard<std::mutex> l(g_lock);
    const double to = std::clamp(double(z), kZoomMin, kZoomMax);
    if (to != g_zoom) g_zoom = to, ++g_change;
}
void SetRoll(float r) {
    double now;
    {
        std::lock_guard<std::mutex> l(g_lock);
        if (!g_placed || !g_free) return;
        now = RollOf(g_cam);
    }
    if (std::fabs(r - now) > 1e-4) Move(Steer{0, 0, 0, 0, 0, 0, float(r - now), 1});
}
void Hide(bool party) {
    std::lock_guard<std::mutex> l(g_lock);
    if (party != g_hide) g_hide = party, ++g_change;
}
void Enlarge(int k) {
    std::lock_guard<std::mutex> l(g_lock);
    if (k != g_big) g_big = k, ++g_change;
}
bool Made(int k) {
    std::lock_guard<std::mutex> l(g_lock);
    return g_made == k;
}

/* ---- eg_scene.cpp's */
void Init(Vulkan::Device& dev, const void* shm) {
    g_dev = &dev;
    g_set = shm ? reinterpret_cast<const GpuSettings*>(static_cast<const uint8_t*>(shm) + XSG_GPU_SETTINGS_OFF) : nullptr;
    Vulkan::ResourceLayout l;
    l.sets[0].sampled_image_mask = 3;
    l.sets[0].storage_image_mask = 4;
    for (int i = 0; i < 3; ++i) l.sets[0].meta[i].array_size = 1;
    l.push_constant_size = 64;
    g_prog = dev.request_program(dev.request_shader(kGrade, sizeof kGrade, &l));
    g_prog_hdr = dev.request_program(dev.request_shader(kGradeHdr, sizeof kGradeHdr, &l));
    warm::Name(g_prog, "eg.photo"), warm::Name(g_prog_hdr, "eg.photo_hdr");      // (made ahead: its first use in a run stalled the picture)
}

void Came(const StepRef& s) {
    std::lock_guard<std::mutex> l(g_lock);
    g_newest = !s->f.large && !s->f.parts.empty();
    if (g_newest) g_ready = s;
}

const Vulkan::ImageHandle& Image() {
    std::unique_lock<std::mutex> l(g_lock);
    if (!g_up || !g_ready) return g_image = {};
    if (g_step != g_ready) {
        g_step = g_ready;
        g_way = std::make_unique<Way>(g_step, g_step, -1);
        if (g_way->Cut()) g_way.reset();
        g_free = g_way != nullptr;
        if (g_way) g_lens = g_way->Main(), g_main = g_lens.at;
        if (!g_placed) {
            g_placed = true;
            if (g_way) {
                Place();
                // the focus where the party's leader stands, when the game has said who that is (photo.c)
                const uint32_t lead = g_set ? __atomic_load_n(&g_set->photo_leader, __ATOMIC_ACQUIRE) : 0;
                for (const auto& p : g_step->f.parts)
                    if (lead && p.p.slot == lead && (p.p.status & 1)) {
                        const Mat at = xsgmid::From(p.p.place);
                        const double d[3] = {at.m[3][0] - g_main.m[3][0], at.m[3][1] - g_main.m[3][1], at.m[3][2] - g_main.m[3][2]};
                        g_grade.focus = float(std::clamp(std::sqrt(Dot(d, d)), 0.5, 60.0));
                        break;
                    }
            }
        }
        ++g_change;
    }
    if (g_drawn == g_change && g_image && g_version == picture::Version()) return g_image;
    const uint64_t change = g_change;
    const int big = g_big;
    const Grade grade = g_grade;
    xsglook::Eye e = {};
    xsgmid::To(g_main, e.newer), xsgmid::To(g_cam, e.now), e.zoom = float(g_zoom);
    uint32_t hide[2] = {0, 0};
    if (g_hide && g_set) hide[0] = __atomic_load_n(&g_set->photo_party[0], __ATOMIC_ACQUIRE), hide[1] = __atomic_load_n(&g_set->photo_party[1], __ATOMIC_ACQUIRE);
    l.unlock();

    const Frame* f = g_way ? &g_way->At(1, &e, 0) : &g_step->f;
    Frame without;
    if (hide[0] | hide[1]) {
        without = *f;
        auto party = [&](const Item& i) {
            const uint32_t s = i.kind == Item::kPart ? without.parts[i.index].p.slot : 0;
            return s >= 1 && s <= 64 && (hide[(s - 1) >> 5] >> ((s - 1) & 31) & 1);
        };
        without.items.erase(std::remove_if(without.items.begin(), without.items.end(), party), without.items.end());
        f = &without;
    }
    picture::Enlarge(big);
    Vulkan::ImageHandle img = DrawFrame(*f, 0, 0);
    picture::Enlarge(0);
    img = Post(std::move(img), grade, g_way.get());
    l.lock();
    g_image = std::move(img);
    g_drawn = change, g_made = big;
    g_version = picture::Version();
    return g_image;
}

Vulkan::ImageHandle Shown() {
    std::lock_guard<std::mutex> l(g_lock);
    return g_up ? g_image : Vulkan::ImageHandle();
}

}  // namespace eg::photo
