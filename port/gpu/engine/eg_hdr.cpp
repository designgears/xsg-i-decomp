/* HDR output.  See eg_hdr.h. */
#include "eg_hdr.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>

#include "../menu/cfg.h"
#include "eg_warm.h"
#include "xsg_lang.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

namespace eg::hdr {
namespace {

const uint32_t kVert[] = {
#include "crt.vert.inc"
};
const uint32_t kFrag[] = {
#include "eg_hdr.frag.inc"
};

Vulkan::Device* g_dev;
Vulkan::Program* g_prog;
Vulkan::ImageHandle g_canvas;
struct { bool on = false; float white = 1, headroom = 1; } g_screen;
std::atomic<Kind> g_kind{Kind::kNone};
bool g_failed;                          /* the swapchain had none of the formats asked for */
struct { unsigned version = ~0u; bool on = false; std::string white, peak, format; } g_set;
std::string g_test;                     /* [debug] hdr_test: a folder */
uint32_t g_looks;
double g_best = -1;                     /* the most pixels above white a look has kept */

void Settings() {
    if (g_set.version == xsgcfg::Version()) return;
    g_set.version = xsgcfg::Version();
    g_set.on = xsgcfg::GetBool("display.hdr");
    g_set.white = xsgcfg::Get("display.hdr_white"), g_set.peak = xsgcfg::Get("display.hdr_peak"), g_set.format = xsgcfg::Get("display.hdr_format");
}

const char* Name(Kind k) { return k == Kind::kScRgb ? "scRGB" : k == Kind::kHdr10 ? "HDR10" : "SDR"; }

/* eg_hdr.frag's formula, for the self test: nits of BT.709 */
void Expect(const float c[3], float white, float peak, float l[3]) {
    float most = 0;
    for (int k = 0; k < 3; ++k) l[k] = std::pow(std::max(c[k], 0.0f), 2.2f) * white, most = std::max(most, l[k]);
    if (most <= white) return;
    const float room = peak - white, to = room > 0 ? white + room * (1 - std::exp((white - most) / room)) : white;
    for (int k = 0; k < 3; ++k) l[k] *= to / most;
}
constexpr float kWide[3][3] = {{0.627404f, 0.329283f, 0.043313f}, {0.069097f, 0.919540f, 0.011362f}, {0.016391f, 0.088013f, 0.895595f}};
constexpr float kNarrow[3][3] = {{1.660491f, -0.587641f, -0.072850f}, {-0.124550f, 1.132900f, -0.008349f}, {-0.018151f, -0.100579f, 1.118730f}};
float Pq(float nits) {
    const float y = std::pow(std::clamp(nits / 10000.0f, 0.0f, 1.0f), 0.1593017578125f);
    return std::pow((0.8359375f + 18.8515625f * y) / (1 + 18.6875f * y), 78.84375f);
}
float Unpq(float e) {
    const float p = std::pow(std::clamp(e, 0.0f, 1.0f), 1 / 78.84375f);
    return 10000.0f * std::pow(std::max(p - 0.8359375f, 0.0f) / (18.8515625f - 18.6875f * p), 1 / 0.1593017578125f);
}
float Half(uint16_t h) {
    const int e = h >> 10 & 31, m = h & 1023;
    const float v = e == 0 ? std::ldexp(float(m), -24) : e == 31 ? INFINITY : std::ldexp(float(m | 1024), e - 25);
    return h >> 15 ? -v : v;
}
/* A pixel of an encoded image, back to nits of BT.709 */
void Decode(const uint8_t* px, Kind kind, float l[3]) {
    if (kind == Kind::kScRgb) {
        for (int k = 0; k < 3; ++k) l[k] = Half(uint16_t(px[2 * k] | px[2 * k + 1] << 8)) * 80.0f;
        return;
    }
    const uint32_t v = uint32_t(px[0]) | uint32_t(px[1]) << 8 | uint32_t(px[2]) << 16 | uint32_t(px[3]) << 24;
    float w[3];
    for (int k = 0; k < 3; ++k) w[k] = Unpq(float(v >> 10 * k & 1023) / 1023.0f);
    for (int k = 0; k < 3; ++k) l[k] = kNarrow[k][0] * w[0] + kNarrow[k][1] * w[1] + kNarrow[k][2] * w[2];
}

void Draw(Vulkan::CommandBuffer& cmd, const Vulkan::ImageView& from, const Vulkan::ImageView& to, Kind kind, float white, float peak) {
    const Vulkan::Image& out = to.get_image();
    const bool chain = out.is_swapchain_image();
    if (chain) cmd.swapchain_touch_in_stages(VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
    cmd.image_barrier(out, VK_IMAGE_LAYOUT_UNDEFINED, chain ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
                      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = 1;
    rp.color_attachments[0] = &to;
    rp.store_attachments = 1;
    cmd.begin_render_pass(rp);
    cmd.set_program(g_prog);
    cmd.set_opaque_state();
    cmd.set_depth_test(false, false);
    cmd.set_cull_mode(VK_CULL_MODE_NONE);   /* crt.vert's triangle winds the other way */
    cmd.set_texture(0, 0, from, Vulkan::StockSampler::NearestClamp);
    const struct { float white, peak; int32_t kind; } push = {white, peak, kind == Kind::kScRgb ? 1 : 2};
    cmd.push_constants(&push, 0, sizeof push);
    cmd.draw(3);
    cmd.end_render_pass();
}

Vulkan::ImageHandle Target(uint32_t w, uint32_t h, VkFormat format) {
    auto ci = Vulkan::ImageCreateInfo::render_target(w, h, format);
    ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    return g_dev->create_image(ci);
}
/* An image the encoder has written (COLOR_ATTACHMENT_OPTIMAL), on the CPU */
std::vector<uint8_t> Read(const Vulkan::Image& img) {
    const uint32_t w = img.get_width(), h = img.get_height(), bytes = img.get_format() == VK_FORMAT_R16G16B16A16_SFLOAT ? 8 : 4;
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::CachedHost;
    bi.size = VkDeviceSize(w) * h * bytes;
    auto buf = g_dev->create_buffer(bi);
    auto cmd = g_dev->request_command_buffer();
    cmd->image_barrier(img, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    cmd->copy_image_to_buffer(*buf, img, 0, {}, {w, h, 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
    Vulkan::Fence fence;
    g_dev->submit(cmd, &fence);
    fence->wait();
    const auto* p = static_cast<const uint8_t*>(g_dev->map_host_buffer(*buf, Vulkan::MEMORY_ACCESS_READ_BIT));
    std::vector<uint8_t> v(p, p + bi.size);
    g_dev->unmap_host_buffer(*buf, Vulkan::MEMORY_ACCESS_READ_BIT);
    return v;
}

/* A test picture through the encoder, both ways, against the formula: 256 grey steps, the three primaries, and highlights from white to
   five times as bright as it */
void SelfTest() {
    constexpr uint32_t kW = 256, kH = 5;
    std::vector<float> in(kW * kH * 4, 1.0f);
    for (uint32_t x = 0; x < kW; ++x)
        for (uint32_t y = 0; y < kH; ++y) {
            float* const c = &in[(y * kW + x) * 4];
            const float s = float(x) / 255.0f;
            c[0] = y == 0 || y == 1 ? s : 0, c[1] = y == 0 || y == 2 ? s : 0, c[2] = y == 0 || y == 3 ? s : 0;
            if (y == 4) c[0] = c[1] = c[2] = std::pow(1 + 4 * s, 1 / 2.2f);
        }
    const Vulkan::ImageInitialData init = {in.data(), 0, 0};
    auto from = g_dev->create_image(Vulkan::ImageCreateInfo::immutable_2d_image(kW, kH, VK_FORMAT_R32G32B32A32_SFLOAT), &init);
    std::string out;
    char line[256];
    static const float kScreens[2][2] = {{200, 1000}, {80, 80}};      /* (white, peak) */
    for (const auto& wp : kScreens)
        for (const Kind kind : {Kind::kScRgb, Kind::kHdr10}) {
            auto to = Target(kW, kH, kind == Kind::kScRgb ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_A2B10G10R10_UNORM_PACK32);
            auto cmd = g_dev->request_command_buffer();
            Draw(*cmd, from->get_view(), to->get_view(), kind, wp[0], wp[1]);
            g_dev->submit(cmd);
            const std::vector<uint8_t> px = Read(*to);
            float worst = 0, worst_code = 0, white = 0;
            for (uint32_t i = 0; i < kW * kH; ++i) {
                float want[3], got[3];
                Expect(&in[i * 4], wp[0], wp[1], want);
                Decode(&px[i * (kind == Kind::kScRgb ? 8 : 4)], kind, got);
                if (i == kW - 1) white = got[1];
                for (int k = 0; k < 3; ++k) {
                    if (want[k] > 1) worst = std::max(worst, std::fabs(got[k] / want[k] - 1));
                    if (kind == Kind::kScRgb) continue;
                    const float wide = kWide[k][0] * want[0] + kWide[k][1] * want[1] + kWide[k][2] * want[2];
                    const uint32_t v = uint32_t(px[i * 4]) | uint32_t(px[i * 4 + 1]) << 8 | uint32_t(px[i * 4 + 2]) << 16 | uint32_t(px[i * 4 + 3]) << 24;
                    worst_code = std::max(worst_code, std::fabs(float(v >> 10 * k & 1023) - Pq(wide) * 1023.0f));
                }
            }
            std::snprintf(line, sizeof line, "%s, white %.0f, peak %.0f nits: white comes out at %.2f nits; worst %.3f %% off the formula above 1 nit%s",
                          Name(kind), wp[0], wp[1], white, worst * 100, kind == Kind::kHdr10 ? "" : "\n");
            out += line;
            if (kind == Kind::kHdr10) std::snprintf(line, sizeof line, ", %.2f of the 1023 steps at most\n", worst_code), out += line;
        }
    std::fprintf(stderr, "[hdr] self test:\n%s", out.c_str());
    if (FILE* f = std::fopen((g_test + "/hdr_selftest.txt").c_str(), "w")) std::fputs(out.c_str(), f), std::fclose(f);
}

}  // namespace

void Init(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout vl, fl;
    vl.output_mask = 1;
    fl.output_mask = 1;
    fl.sets[0].sampled_image_mask = 1;
    fl.sets[0].meta[0].array_size = 1;
    fl.push_constant_size = 12;
    g_prog = dev.request_program(dev.request_shader(kVert, sizeof kVert, &vl), dev.request_shader(kFrag, sizeof kFrag, &fl));
    warm::Name(g_prog, "eg.hdr");
    if (const char* t = xsgcfg::CStr("debug.hdr_test"); t && *t) {
        g_test = t;
        g_screen = {true, 2.5f, 5.0f};          /* a screen of 200 and 1000 nits, as SDL would say it */
        Settings();
        const auto f = Formats().front();
        g_kind = f == Vulkan::BackbufferFormat::scRGB ? Kind::kScRgb : f == Vulkan::BackbufferFormat::HDR10 ? Kind::kHdr10 : Kind::kNone;
        std::fprintf(stderr, "[hdr] test without a screen: %s, white %.0f, peak %.0f nits, into %s\n", Name(g_kind), White(), Peak(), g_test.c_str());
        SelfTest();
    }
}

void SetScreen(bool on, float white, float headroom) {
    if (on != g_screen.on || white != g_screen.white || headroom != g_screen.headroom)
        std::fprintf(stderr, "[hdr] the screen: HDR %s, SDR white %.0f nits, %.1f times brighter at most\n", on ? "on" : "off", white * 80, headroom);
    g_screen = {on, white, headroom};
}
bool ScreenOn() { return g_screen.on; }

std::vector<Vulkan::BackbufferFormat> Formats() {
    using F = Vulkan::BackbufferFormat;
    Settings();
    if (!g_set.on || !g_screen.on) return {F::UNORM};
    /* scRGB first: Windows puts the desktop together in it, and it has no steps of its own */
    if (g_set.format == "hdr10") return {F::HDR10, F::UNORM};
    if (g_set.format == "scrgb") return {F::scRGB, F::UNORM};
    return {F::scRGB, F::HDR10, F::UNORM};
}

void Took(VkColorSpaceKHR space) {
    const Kind k = space == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT ? Kind::kScRgb : space == VK_COLOR_SPACE_HDR10_ST2084_EXT ? Kind::kHdr10 : Kind::kNone;
    g_failed = k == Kind::kNone && Formats().size() > 1;
    if (k != g_kind) std::fprintf(stderr, "[hdr] output: %s, white %.0f, peak %.0f nits%s\n", Name(k), White(), Peak(), g_failed ? " (the driver offers no HDR format for this window)" : "");
    g_kind = k;
}

Kind On() { return g_kind; }
const char* Why() {
    if (!g_screen.on) return N_("Your display is not in HDR mode. Switch HDR on in the system's display settings first.");   // (translated where it is shown)
    return g_failed ? N_("The graphics driver offers no HDR format for this window.") : nullptr;
}

float White() {
    Settings();
    return g_set.white == "auto" ? std::clamp(g_screen.white * 80.0f, 80.0f, 500.0f) : float(std::atof(g_set.white.c_str()));
}
float Peak() {
    Settings();
    const float white = White(), peak = g_set.peak != "auto" ? float(std::atof(g_set.peak.c_str())) : g_screen.headroom > 1 ? white * g_screen.headroom : 1000.0f;
    return std::max(peak, white);
}

VkHdrMetadataEXT Metadata() {
    VkHdrMetadataEXT m = {VK_STRUCTURE_TYPE_HDR_METADATA_EXT};
    m.displayPrimaryRed = {0.708f, 0.292f}, m.displayPrimaryGreen = {0.170f, 0.797f}, m.displayPrimaryBlue = {0.131f, 0.046f}, m.whitePoint = {0.3127f, 0.3290f};
    m.maxLuminance = m.maxContentLightLevel = Peak(), m.minLuminance = 0.005f, m.maxFrameAverageLightLevel = White();
    return m;
}

VkFormat Format() {
    const Kind k = g_kind;
    return k == Kind::kScRgb ? VK_FORMAT_R16G16B16A16_SFLOAT : k == Kind::kHdr10 ? VK_FORMAT_A2B10G10R10_UNORM_PACK32 : VK_FORMAT_R8G8B8A8_UNORM;
}

const Vulkan::ImageView& Canvas(uint32_t w, uint32_t h) {
    if (!g_canvas || g_canvas->get_width() != w || g_canvas->get_height() != h) {
        auto ci = Vulkan::ImageCreateInfo::render_target(w, h, VK_FORMAT_R16G16B16A16_SFLOAT);
        ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ci.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
        g_canvas = g_dev->create_image(ci);
    }
    return g_canvas->get_view();
}

void Encode(Vulkan::CommandBuffer& cmd, const Vulkan::ImageView& to) {
    /* (the canvas comes from the interface's pass, or from the blits when there was none) */
    cmd.image_barrier(*g_canvas, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT,
                      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    Draw(cmd, g_canvas->get_view(), to, g_kind, White(), Peak());
    /* the next picture's blits into the canvas wait for this one's reading of it */
    cmd.barrier(VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0);
}

void Look(Vulkan::Device&, const Vulkan::Image& out) {
    const Kind kind = g_kind;
    if (g_test.empty() || kind == Kind::kNone || ++g_looks % 30) return;
    const uint32_t w = out.get_width(), h = out.get_height(), bytes = kind == Kind::kScRgb ? 8 : 4;
    const std::vector<uint8_t> px = Read(out);
    const float white = White(), peak = Peak();
    /* the picture as the screen would show it with its peak at the top (so: darker), and the SDR part in grey with what is brighter
       than white in colour, from yellow just above it to red at the peak */
    std::vector<uint8_t> look(size_t(w) * h * 3), glow(size_t(w) * h * 3);
    double most = 0, above = 0, all = 0;
    for (size_t i = 0; i < size_t(w) * h; ++i) {
        float l[3];
        Decode(&px[i * bytes], kind, l);
        const float m = std::max({l[0], l[1], l[2]}), y = 0.2126f * l[0] + 0.7152f * l[1] + 0.0722f * l[2];
        most = std::max<double>(most, m), all += y, above += m > white * 1.01f;
        for (int k = 0; k < 3; ++k) look[i * 3 + k] = uint8_t(std::lround(255 * std::pow(std::clamp(l[k] / peak, 0.0f, 1.0f), 1 / 2.2f)));
        const float grey = 255 * std::pow(std::clamp(y / white, 0.0f, 1.0f), 1 / 2.2f), t = std::clamp((m - white) / std::max(peak - white, 1.0f), 0.0f, 1.0f);
        if (m > white * 1.01f) glow[i * 3] = 255, glow[i * 3 + 1] = uint8_t(std::lround(255 * (1 - t))), glow[i * 3 + 2] = 0;
        else glow[i * 3] = glow[i * 3 + 1] = glow[i * 3 + 2] = uint8_t(std::lround(grey));
    }
    /* (the picture with the most highlights so far: a spell is over in a moment) */
    if (above <= g_best) return;
    g_best = above;
    stbi_write_png((g_test + "/hdr_look.png").c_str(), int(w), int(h), 3, look.data(), int(w * 3));
    stbi_write_png((g_test + "/hdr_glow.png").c_str(), int(w), int(h), 3, glow.data(), int(w * 3));
    if (FILE* f = std::fopen((g_test + "/hdr_frame.txt").c_str(), "w")) {
        std::fprintf(f, "%s %ux%u, white %.0f, peak %.0f nits: brightest %.0f nits, %.2f %% of the pixels above white, on average %.1f nits\n", Name(kind), w, h, white, peak, most,
                     100 * above / (double(w) * h), all / (double(w) * h));
        std::fclose(f);
    }
}

}  // namespace eg::hdr
