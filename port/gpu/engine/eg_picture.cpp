/* The size of the scene, its way to the window and the picture's last step.  See eg_picture.h. */
#include "eg_picture.h"
#include "eg_taa.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

#include "../menu/cfg.h"
#include "eg_card.h"
#include "eg_glow.h"
#include "eg_hdr.h"
#include "eg_post.h"
#include "eg_room.h"
#include "eg_side.h"
#include "eg_warm.h"

namespace eg::picture {
namespace {

const uint32_t kAlongX[] = {
#include "eg_picture_x.comp.inc"
};
const uint32_t kAlongY[] = {
#include "eg_picture_y.comp.inc"
};
const uint32_t kSmooth[] = {
#include "eg_picture_smooth.comp.inc"
};
const uint32_t kFineEdges[] = {
#include "eg_fine_edges.comp.inc"
};
const uint32_t kFineWeights[] = {
#include "eg_fine_weights.comp.inc"
};
const uint32_t kFineBlend[] = {
#include "eg_fine_blend.comp.inc"
};
const uint32_t kSharpen[] = {
#include "eg_picture_sharpen.comp.inc"
};
const uint32_t kFinish[] = {
#include "eg_picture_finish.comp.inc"
};
const uint32_t kFinishHdr[] = {
#include "eg_picture_finish_hdr.comp.inc"
};

Vulkan::Device* g_dev;
Vulkan::Program *g_x, *g_y, *g_smooth, *g_sharpen, *g_fine_edges, *g_fine_weights, *g_fine_blend, *g_finish, *g_finish_hdr;
bool g_fine;                            /* the card draws into 16 bit integers, and blends there */

/* ---- The size ---------------------------------------------------------------------------------------- */

struct { uint32_t wide = 512, w = 512, h = 448; int scale = 1; hdr::Kind hdr = hdr::Kind::kNone; } g_window;
unsigned g_version;
int g_enlarge;                          /* Enlarge */
struct { unsigned version = ~0u; bool exact = true, automatic = false; int smooth = 0, sharpen = 0; double percent = 100; } g_set;

}  // namespace

Card Memory() {
    Vulkan::HeapBudget heaps[VK_MAX_MEMORY_HEAPS] = {};
    g_dev->get_memory_budget(heaps);
    const auto& mem = g_dev->get_memory_properties();
    Card c;
    for (uint32_t i = 0; i < mem.memoryHeapCount; ++i)      // (the largest of the card's heaps: the others are the small window the CPU writes through)
        if ((mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) && heaps[i].budget_size > c.budget) c = {heaps[i].device_usage, heaps[i].budget_size, heaps[i].tracked_usage};
    return c;
}

namespace {
/* resolution = auto: the most samples that fit the card's memory and half of the time a picture is shown.  It goes down when
   kPictures of them took too long (as far as their time says), and up again when the next size would fit; one that has failed is not
   tried for a while, longer each time.  A card in the processor (or the processor itself) begins at the window's size: at twice it
   the built-in Radeon of a Ryzen 9800X3D took 40 ms a picture, two seconds of stutter at each start. */
constexpr double kSizes[] = {2.0, 1.41, 1.0, 0.75, 0.67, 0.5};
constexpr int kCount = 6, kPictures = 120, kSoon = 30;
struct {
    int at = -1;
    uint32_t w = 0, h = 0, n = 0, calm = 0;
    double ms = 0;                      /* the card's, all of the last pictures */
    uint32_t wait[kCount] = {}, failed[kCount] = {};
} g_auto;

/* Counted in the street and in ev2450: the picture, two buffers beside it and the scratch, depth and stencil, the filter's half */
uint64_t Bytes(double r) { return uint64_t(double(g_window.w) * double(g_window.h) * (r * r * (4 * 8 + 8) + r * 8)); }
/* Whether the scene's targets fit: into half of what is free now, theirs included */
bool Fits(double r, double now) {
    const Card c = Memory();
    return Bytes(r) * 2 <= c.budget - std::min(c.budget, c.used) + (now > 0 ? Bytes(now) : 0);
}
double Automatic(int64_t period) {
    auto& a = g_auto;
    /* (at most a third of a step at 30 a second: a fight costs three times the room before it, and its first pictures come at the room's size) */
    const double have = std::clamp(double(period ? period : 16000000) * 0.5e-6, 1.0, 11.0);
    auto go = [&](int to, const char* why) {
        std::fprintf(stderr, "[engine] resolution: %.2f of the window (%s; %.2f ms of %.1f)\n", kSizes[to], why, a.n ? a.ms / a.n : 0.0, have);
        a.at = to, a.n = 0, a.ms = 0;
        ++g_version;
    };
    if (a.at < 0 || a.w != g_window.w || a.h != g_window.h) {
        a.w = g_window.w, a.h = g_window.h;
        const VkPhysicalDeviceType type = g_dev->get_gpu_properties().deviceType;
        int to = type == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU || type == VK_PHYSICAL_DEVICE_TYPE_CPU ? 2 : 0;
        while (to + 1 < kCount && !Fits(kSizes[to], a.at < 0 ? 0 : kSizes[a.at])) ++to;
        go(to, "the window, and the card's memory");
        std::fill(std::begin(a.wait), std::end(a.wait), 0u), std::fill(std::begin(a.failed), std::end(a.failed), 0u);
        return kSizes[a.at];
    }
    if (a.n < kPictures && (a.n < kSoon || a.ms / a.n < have * 1.5)) return kSizes[a.at];     // (far over: no need to wait for all)
    /* Rounds of kPictures: 16 s at 60 pictures a second after a size's first failure, then 32, 64, 128.  An effect's moment cost a
       minute of blur (30 rounds) when all waited as long; a size that keeps failing is soon left alone. */
    const auto failed = [&](int at) { a.wait[at] = 8u << std::min(a.failed[at]++, 3u); };
    const double took = a.ms / a.n;
    for (uint32_t& w : a.wait) w -= w > 0;
    if (a.at + 1 < kCount && took > have) {
        /* straight to the size the time says fits: a step each kPictures would stutter for seconds from 2.0 down */
        int to = a.at + 1;
        while (to + 1 < kCount && took * std::pow(kSizes[to] / kSizes[a.at], 2) > have) ++to;
        failed(a.at), go(to, "the time");
    }
    else if (a.at + 1 < kCount && !Fits(kSizes[a.at], kSizes[a.at])) failed(a.at), go(a.at + 1, "the card's memory");
    else if (a.at > 0 && !a.wait[a.at - 1] && took * std::pow(kSizes[a.at - 1] / kSizes[a.at], 2) < have * 0.8 && Fits(kSizes[a.at - 1], kSizes[a.at])) go(a.at - 1, "there is time");
    else a.n = 0, a.ms = 0;
    return kSizes[a.at];
}

/* ---- The card's time --------------------------------------------------------------------------------- */

struct Lapped { Vulkan::QueryPoolHandle at; int pass; };
struct Times { Vulkan::QueryPoolHandle t[3]; double size; uint32_t parts; std::vector<Lapped> laps; };   /* parts: drawn in it */
std::deque<Times> g_times;
Times g_now;
struct { double all = 0, last = 0, most = 0, pass[kPasses] = {}; uint32_t n = 0; } g_log;
bool g_prof;                            /* [debug] gpu_prof */
void Poll() {
    const double ms = double(g_dev->get_gpu_properties().limits.timestampPeriod) * 1e-6;
    // a counter of fewer bits than 64 (36 on many Intel cards) wraps, and across that a plain difference is years
    const uint32_t bits = g_dev->get_queue_info().timestamp_valid_bits;
    const uint64_t mask = bits >= 64 ? ~uint64_t(0) : (uint64_t(1) << bits) - 1;
    const auto took = [&](const Vulkan::QueryPoolHandle& from, const Vulkan::QueryPoolHandle& to) { return double((to->get_timestamp_ticks() - from->get_timestamp_ticks()) & mask) * ms; };
    while (!g_times.empty() && g_times.front().t[2]->is_signalled()) {
        const Times& t = g_times.front();
        const double all = took(t.t[0], t.t[2]);
        /* A picture without parts (a fight or a room loading, black) cost 1.9 ms where the fight after it took 28 at the size that
           bought, and the first second after one pays for what is used for the first time (60 ms): neither says what the next ones take */
        if (!t.parts) g_auto.calm = 60;
        else if (g_auto.calm) --g_auto.calm;
        else if (g_auto.at >= 0 && t.size == kSizes[g_auto.at]) g_auto.ms += all, g_auto.n++;
        g_log.all += all, g_log.most = std::max(g_log.most, all), g_log.n++;
        if (t.t[1]) g_log.last += took(t.t[1], t.t[2]);
        const Vulkan::QueryPoolHandle* from = &t.t[0];
        for (const Lapped& l : t.laps) g_log.pass[l.pass] += took(*from, l.at), from = &l.at;
        g_times.pop_front();
    }
    if (!g_prof || g_log.n < 60) return;
    std::fprintf(stderr, "[prof] engine: %.2f ms on the card a picture (the longest %.2f), %.2f of them from the scene's end on (%u pictures, %.2f of the window)\n",
                 g_log.all / g_log.n, g_log.most, g_log.last / g_log.n, g_log.n, g_set.exact ? 0.0 : g_set.automatic && g_auto.at >= 0 ? kSizes[g_auto.at] : g_set.percent / 100);
    std::fprintf(stderr, "[prof] engine passes: sides %.2f, parts %.2f, prims %.2f, prims over all of it %.2f, the scene's end %.2f, after it %.2f, finish %.2f ms\n",
                 g_log.pass[kSidesPass] / g_log.n, g_log.pass[kPartsPass] / g_log.n, g_log.pass[kPrimsPass] / g_log.n, g_log.pass[kFullPass] / g_log.n,
                 g_log.pass[kEndPass] / g_log.n, g_log.pass[kAfterPass] / g_log.n, g_log.pass[kFinishPass] / g_log.n);
    g_log = {};
}

/* ---- Images ------------------------------------------------------------------------------------------ */

struct Free { Vulkan::ImageHandle img; uint32_t since; };
std::vector<Free> g_free;
uint32_t g_pictures;

constexpr VkPipelineStageFlags2 kAll = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
constexpr VkAccessFlags2 kWrite = VK_ACCESS_2_MEMORY_WRITE_BIT, kRead = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
void Barrier(Vulkan::CommandBuffer& cmd) { cmd.barrier(kAll, kWrite, kAll, kRead); }

void Run(Vulkan::CommandBuffer& cmd, Vulkan::Program* prog, const Vulkan::Image& to, const Vulkan::Image& from, const Vulkan::Image& scene) {
    cmd.set_program(prog);
    cmd.set_texture(0, 0, from.get_view(), Vulkan::StockSampler::NearestClamp);
    if (prog == g_y || prog == g_fine_blend) cmd.set_texture(0, 1, scene.get_view(), Vulkan::StockSampler::NearestClamp);
    cmd.set_storage_texture(0, 2, to.get_view());
    const int32_t pc[4] = {int32_t(to.get_width()), int32_t(to.get_height()), int32_t(scene.get_width()), int32_t(scene.get_height())};
    cmd.push_constants(pc, 0, sizeof pc);
    cmd.dispatch((to.get_width() + 7) / 8, (to.get_height() + 7) / 8, 1);
    Barrier(cmd);
}

/* renderer.antialiasing: 1 Fast (morphological, in one pass), 2 Fine (eg_fine.comp: edges, their weights, the blend), 3 over time (eg_taa.h;
   Fine where it cannot) */
void Smooth(Vulkan::CommandBuffer& cmd, int how, const Vulkan::Image& to, const Vulkan::Image& from) {
    if (how == 3 && taa::Resolve(cmd, to, from)) return;
    if (how == 3) how = 2;
    if (how != 2) return Run(cmd, g_smooth, to, from, from);
    auto edges = Take(from.get_width(), from.get_height(), VK_FORMAT_R8G8B8A8_UNORM, true), weights = Take(from.get_width(), from.get_height(), VK_FORMAT_R8G8B8A8_UNORM, true);
    if (!edges || !weights) {         // (no room on the card: the fast way, which needs nothing of its own)
        Give(std::move(edges)), Give(std::move(weights));
        return Run(cmd, g_smooth, to, from, from);
    }
    Run(cmd, g_fine_edges, *edges, from, from);
    Run(cmd, g_fine_weights, *weights, *edges, *edges);
    Run(cmd, g_fine_blend, to, from, *weights);
    Give(std::move(edges)), Give(std::move(weights));
}

}  // namespace

void Init(Vulkan::Device& dev) {
    g_dev = &dev;
    g_prof = xsgcfg::CStr("debug.gpu_prof") != nullptr;
    Vulkan::ResourceLayout l;
    l.sets[0].sampled_image_mask = 1;
    l.sets[0].storage_image_mask = 4;
    for (int i = 0; i < 3; ++i) l.sets[0].meta[i].array_size = 1;
    l.push_constant_size = 16;
    g_x = dev.request_program(dev.request_shader(kAlongX, sizeof kAlongX, &l));
    g_smooth = dev.request_program(dev.request_shader(kSmooth, sizeof kSmooth, &l));
    g_sharpen = dev.request_program(dev.request_shader(kSharpen, sizeof kSharpen, &l));
    g_fine_edges = dev.request_program(dev.request_shader(kFineEdges, sizeof kFineEdges, &l));
    g_fine_weights = dev.request_program(dev.request_shader(kFineWeights, sizeof kFineWeights, &l));
    g_finish = dev.request_program(dev.request_shader(kFinish, sizeof kFinish, &l));
    l.sets[0].sampled_image_mask = 3;
    g_y = dev.request_program(dev.request_shader(kAlongY, sizeof kAlongY, &l));
    g_fine_blend = dev.request_program(dev.request_shader(kFineBlend, sizeof kFineBlend, &l));
    l.sets[0].sampled_image_mask = 11;
    l.sets[0].meta[3].array_size = 1;
    l.push_constant_size = 24;
    g_finish_hdr = dev.request_program(dev.request_shader(kFinishHdr, sizeof kFinishHdr, &l));
    warm::Name(g_x, "eg.picture_x"), warm::Name(g_y, "eg.picture_y"), warm::Name(g_smooth, "eg.picture_smooth"), warm::Name(g_sharpen, "eg.picture_sharpen"), warm::Name(g_finish, "eg.picture_finish"), warm::Name(g_finish_hdr, "eg.picture_finish_hdr");
    warm::Name(g_fine_edges, "eg.fine_edges"), warm::Name(g_fine_weights, "eg.fine_weights"), warm::Name(g_fine_blend, "eg.fine_blend");
    glow::Init(dev);
    post::Init(dev);
    taa::Init(dev);
    hdr::Init(dev);
    g_fine = dev.image_format_is_supported(VK_FORMAT_R16G16B16A16_UNORM, VK_FORMAT_FEATURE_2_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_2_STORAGE_IMAGE_BIT |
                                                                             VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_2_BLIT_SRC_BIT | VK_FORMAT_FEATURE_2_BLIT_DST_BIT);
    g_fine = g_fine && !card::Basic();
    if (!g_fine) std::fprintf(stderr, "[engine] no 16 bit targets on this card: resolution = exact\n");
}

static void Settings();
void Window(uint32_t wide, int scale, uint32_t w, uint32_t h) {
    w = std::max(w, 16u), h = std::max(h, 16u);
    const hdr::Kind lit = hdr::On();
    if (g_window.wide != wide || g_window.scale != scale || g_window.w != w || g_window.h != h || g_window.hdr != lit) ++g_version;
    g_window.wide = wide, g_window.scale = scale, g_window.w = w, g_window.h = h, g_window.hdr = lit;
    WantSides(2, lit != hdr::Kind::kNone);       /* (what glows, and what lies under a pixel) */
    Settings();
}

static void Settings() {
    if (g_set.version == xsgcfg::Version()) return;
    g_set.version = xsgcfg::Version();
    ++g_version;
    const std::string r = xsgcfg::Get("renderer.resolution");
    g_set.exact = !g_fine || r == "exact";
    g_set.automatic = r == "auto";
    g_set.percent = std::clamp(std::atof(r.c_str()), 25.0, 400.0);
    g_set.smooth = std::clamp(xsgcfg::GetInt("renderer.antialiasing"), 0, 3);
    g_set.sharpen = std::clamp(xsgcfg::GetInt("renderer.sharpen"), 0, 100);
    if (!g_set.automatic) g_auto = {};
}

Plan Next(int64_t period) {
    Settings();                         /* (a test's hold= between two shots of one vblank) */
    Plan p;
    p.wide = float(g_window.wide);
    p.exact = g_set.exact;
    if (p.exact) {
        const uint32_t k = uint32_t(g_window.scale * std::max(g_enlarge, 1));
        p.w = p.sw = g_window.wide * k, p.h = p.sh = 448 * k;
        return p;
    }
    Poll();
    const double r = g_enlarge ? 1 : g_set.automatic ? Automatic(period) : g_set.percent / 100;
    p.w = g_window.w * uint32_t(std::max(g_enlarge, 1)), p.h = g_window.h * uint32_t(std::max(g_enlarge, 1));
    p.sw = uint32_t(std::lround(p.w * r)), p.sh = uint32_t(std::lround(p.h * r));
    if (const double over = double(std::max(p.sw, p.sh)) / card::Most(); over > 1)    // (twice an 8K window is more than most cards make)
        p.sw = uint32_t(p.sw / over), p.sh = uint32_t(p.sh / over);
    p.smooth = r <= 1 || g_set.smooth == 3 ? g_set.smooth : 0;     // (above 100 the samples smooth the edges; over time still calms what shimmers)
    p.glow = glow::Wanted();
    post::Wanted();
    p.format = VK_FORMAT_R16G16B16A16_UNORM;
    return p;
}

unsigned Version() { return g_version; }
bool Exact() { return g_set.exact; }
void Enlarge(int k) {
    if (k != g_enlarge) g_enlarge = k, ++g_version;
}

size_t SceneEnds(const Frame& f) {
    struct Box { float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f; };
    size_t end = 0;
    Box own;                                    // where prims have laid a depth of their own since: the radar tests against that
    for (size_t i = 0; i < f.items.size(); ++i) {
        if (f.items[i].kind == Item::kPart) { end = i + 1, own = {}; continue; }
        const Prim& p = f.prims[f.items[i].index];
        // (before a part nothing is a scene: a clear, or a picture of flat things that has no depth to speak of)
        if (!end || p.copy) continue;
        const bool tested = Bits(p.s.test, 16, 1) && Bits(p.s.test, 17, 2) >= 2, writes = !Bits(p.s.zbuf, 32, 1);
        if (!tested && !writes) continue;
        Box b;
        for (uint32_t k = p.first; k < p.first + p.n; ++k) {
            const PrimVertex& v = f.prim_vertices[k];
            b.x0 = std::min(b.x0, v.x), b.x1 = std::max(b.x1, v.x), b.y0 = std::min(b.y0, v.y), b.y1 = std::max(b.y1, v.y);
        }
        if (!tested) own = {std::min(own.x0, b.x0), std::min(own.y0, b.y0), std::max(own.x1, b.x1), std::max(own.y1, b.y1)};
        else if (b.x0 < own.x0 || b.y0 < own.y0 || b.x1 > own.x1 || b.y1 > own.y1) end = i + 1, own = {};
    }
    return end;
}

bool Unblurred(const Prim& p, PrimVertex* v) {
    if (p.copy || !p.full || p.source < 0 || p.source != p.target || !Bits(p.s.prim, 6, 1)) return false;
    const float tw = float(1u << std::min(10u, Bits(p.s.tex0, 26, 4))), th = float(1u << std::min(10u, Bits(p.s.tex0, 30, 4)));
    bool plain = Bits(p.s.frame, 32, 32) == 0 && Bits(p.s.tex0, 35, 2) == 0 && (p.s.alpha & 0xcf) == 0x44;        // (Cs - Cd) * As or FIX + Cd, whole
    for (uint32_t k = 0; k < p.n; ++k)
        if (std::fabs(v[k].s / v[k].q * tw - v[k].x) > 16 || std::fabs(v[k].t / v[k].q * th - v[k].y) > 16) return false;     // (a zoom, a mosaic: meant to be seen)
    for (uint32_t k = 0; k < p.n; ++k) {
        v[k].s = (v[k].x + 0.5f) / tw, v[k].t = (v[k].y + 0.5f) / th, v[k].q = 1;
        plain = plain && (v[k].rgba & 0xffffff) == 0x808080;
    }
    return plain;
}

Vulkan::ImageHandle Take(uint32_t w, uint32_t h, VkFormat format, bool stored) {
    stored = stored || w <= g_window.w * uint32_t(std::max(g_enlarge, 1));                                    // (what a filter writes; photo mode's too)
    for (size_t i = 0; i < g_free.size(); ++i) {
        if (g_free[i].img->get_width() != w || g_free[i].img->get_height() != h || g_free[i].img->get_format() != format) continue;
        if (stored && !(g_free[i].img->get_create_info().usage & VK_IMAGE_USAGE_STORAGE_BIT)) continue;
        auto img = std::move(g_free[i].img);
        g_free.erase(g_free.begin() + long(i));
        return img;
    }
    auto ci = Vulkan::ImageCreateInfo::render_target(w, h, format);
    ci.usage |= VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | (stored ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
    ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
    ci.layout = Vulkan::ImageLayout::General;
    ci.misc |= Vulkan::IMAGE_MISC_FORCE_NO_DEDICATED_BIT;     // (as Finish's)
    auto img = g_dev->create_image(ci);
    if (!img) room::Failed();       // (each caller goes on without it)
    return img;
}
void LetGo() { g_free.clear(); }
size_t Spares(double* mb) {
    *mb = 0;
    for (const Free& f : g_free) *mb += double(f.img->get_width()) * f.img->get_height() * (f.img->get_format() == VK_FORMAT_R16G16B16A16_UNORM || f.img->get_format() == VK_FORMAT_R16G16B16A16_SFLOAT ? 8 : 4) / 1e6;
    return g_free.size();
}
void Give(Vulkan::ImageHandle&& img) {
    if (img) g_free.push_back({std::move(img), g_pictures});
}

void Convert(Vulkan::CommandBuffer& cmd, const Vulkan::Image& to, const Vulkan::Image& from, bool scene, int smooth, bool glow) {
    const bool same = to.get_width() == from.get_width() && to.get_height() == from.get_height();
    Barrier(cmd);
    if (!scene || (same && !smooth)) {
        if (same && to.get_format() == from.get_format()) cmd.copy_image(to, from);
        else cmd.blit_image(to, from, {0, 0, 0}, {int(to.get_width()), int(to.get_height()), 1}, {0, 0, 0}, {int(from.get_width()), int(from.get_height()), 1}, 0, 0);
        Barrier(cmd);
    } else {
        Vulkan::ImageHandle clean;
        if (smooth) {
            if (!same) clean = Take(from.get_width(), from.get_height(), from.get_format(), true);      // (above 100 % wider than the window: over time is the one that smooths there)
            if (same || clean) Smooth(cmd, smooth, same ? to : *clean, from);     // (no room on the card: not smoothed)
        }
        if (!same) {
            auto half = Take(to.get_width(), from.get_height(), VK_FORMAT_R16G16B16A16_SFLOAT);
            if (half) {
                Run(cmd, g_x, *half, clean ? *clean : from, from);
                Run(cmd, g_y, to, *half, from);
            } else {                    // (no room on the card: the plain scaling)
                cmd.blit_image(to, clean ? *clean : from, {0, 0, 0}, {int(to.get_width()), int(to.get_height()), 1}, {0, 0, 0}, {int(from.get_width()), int(from.get_height()), 1}, 0, 0);
                Barrier(cmd);
            }
            Give(std::move(half));
        }
        Give(std::move(clean));
    }
    /* renderer.sharpen: on the scene at the window's size, before the glow (which would gain edges of its own) and before the interface */
    if (scene && g_set.sharpen && to.get_format() == VK_FORMAT_R16G16B16A16_UNORM)
        if (auto copy = Take(to.get_width(), to.get_height(), to.get_format())) {     // (no room on the card: not sharpened)
            cmd.copy_image(*copy, to);
            Barrier(cmd);
            cmd.set_program(g_sharpen);
            cmd.set_texture(0, 0, copy->get_view(), Vulkan::StockSampler::NearestClamp);
            cmd.set_storage_texture(0, 2, to.get_view());
            const struct { int32_t size[2]; float amount; int32_t unused; } pc = {{int32_t(to.get_width()), int32_t(to.get_height())}, float(g_set.sharpen) * 0.01f, 0};
            cmd.push_constants(&pc, 0, sizeof pc);
            cmd.dispatch((to.get_width() + 7) / 8, (to.get_height() + 7) / 8, 1);
            Barrier(cmd);
            Give(std::move(copy));
        }
    if (const Sides* const sides = scene && glow ? LastSides() : nullptr) glow::Lay(cmd, to, *sides, from.get_width(), from.get_height());
    /* renderer.depth_of_field and renderer.color_grade: last, still before the interface */
    if (scene) post::Lay(cmd, to, LastSides(), from.get_width(), from.get_height());
}

Vulkan::ImageHandle Finish(Vulkan::CommandBuffer& cmd, const Vulkan::Image& from, const Plan& p) {
    const bool lit = g_window.hdr != hdr::Kind::kNone;
    auto ci = Vulkan::ImageCreateInfo::render_target(from.get_width(), from.get_height(), lit ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM);
    ci.usage |= VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT;      // (eg_mouse.cpp writes into it)
    ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    ci.layout = Vulkan::ImageLayout::General;
    ci.misc |= Vulkan::IMAGE_MISC_FORCE_NO_DEDICATED_BIT;     // a new one each picture: memory of its own took 26 to 112 ms now and then (NVIDIA)
    auto out = g_dev->create_image(ci);
    if (!out) {                     // (no room on the card: no new picture; the last one stays on the screen)
        room::Failed();
        return out;
    }
    cmd.image_barrier(*out, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0, kAll, kRead);
    const Sides* const sides = lit ? LastSides() : nullptr;
    if (sides) {
        Barrier(cmd);
        cmd.set_program(g_finish_hdr);
        cmd.set_texture(0, 0, from.get_view(), Vulkan::StockSampler::NearestClamp);
        cmd.set_texture(0, 1, sides->base->get_view(), Vulkan::StockSampler::NearestClamp);
        cmd.set_texture(0, 3, sides->depth->get_view(), Vulkan::StockSampler::NearestClamp);
        cmd.set_storage_texture(0, 2, out->get_view());
        const int32_t m = int32_t(sides->margin);
        const struct { int32_t size[2], from[2]; float more; int32_t margin; } pc = {
            {int32_t(out->get_width()), int32_t(out->get_height())}, {int32_t(sides->base->get_width()) - 2 * m, int32_t(sides->base->get_height()) - 2 * m},
            std::clamp(hdr::Peak() / hdr::White(), 1.0f, 10.0f), m};
        cmd.push_constants(&pc, 0, sizeof pc);
        cmd.dispatch((out->get_width() + 7) / 8, (out->get_height() + 7) / 8, 1);
        Barrier(cmd);
    } else if (p.exact || lit) Convert(cmd, *out, from, false, false);
    else Run(cmd, g_finish, *out, from, from);
    return out;
}

void Began(Vulkan::CommandBuffer& cmd, const Plan& p, uint32_t parts) {
    ++g_pictures;
    g_free.erase(std::remove_if(g_free.begin(), g_free.end(), [](const Free& f) { return g_pictures - f.since > 240; }), g_free.end());
    g_now = {};
    if (p.exact) return;
    g_now.size = g_set.automatic && g_auto.at >= 0 ? kSizes[g_auto.at] : 0, g_now.parts = parts;
    g_now.t[0] = cmd.write_timestamp(kAll);
}
void Ended(Vulkan::CommandBuffer& cmd) {
    if (!g_now.t[0]) return;
    g_now.t[2] = cmd.write_timestamp(kAll);
    g_times.push_back(std::move(g_now));
    if (g_times.size() > 64) g_times.pop_front();
}
void SceneEnded(Vulkan::CommandBuffer& cmd) { if (g_now.t[0]) g_now.t[1] = cmd.write_timestamp(kAll); }
void Lap(Vulkan::CommandBuffer& cmd, int pass) { if (g_prof && g_now.t[0]) g_now.laps.push_back({cmd.write_timestamp(kAll), pass}); }

}  // namespace eg::picture
