#include "eg_book.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include "../pcui/art.h"
#include "command_buffer.hpp"
#include "device.hpp"
#include "eg_draw.h"
#include "eg_light.h"
#include "eg_side.h"
#include "eg_warm.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"
#pragma GCC diagnostic pop

namespace eg {
namespace {

const uint32_t kViewVert[] = {
#include "eg_view.vert.inc"
};
const uint32_t kBookFrag[] = {
#include "eg_book.frag.inc"
};

using book::kArea;
using book::kRow;
using book::kRows;
using book::kSides;
constexpr float kPitch = 0.21f;         /* the view looks down this much (radians, 12 degrees), as one stands before it */
constexpr int kProbe = 64;              /* the first, small pictures, that find where the enemy really reaches */
constexpr float kMargin = 1.04f;        /* around what they found: the pose moves on a little before the large ones are drawn */
constexpr float kLight = 80, kGain = 1.35f;     /* the mean light a sheet is brought toward (of 255), and by at most how much */
constexpr float kWider = 1.2f;          /* a sheet with something on a cell's edge is drawn again this much wider (or taller), ... */
constexpr int kAgain = 2;               /* ... at most so often: a part thinner than the small pictures' pixels (the Fairy's wing tips) */

Vulkan::Device* g_dev;
Vulkan::Program* g_program;

using Clock = std::chrono::steady_clock;
std::mutex g_mu;                        /* g_want, g_when, g_known, g_standing */
std::vector<std::pair<uint32_t, uint32_t>> g_want;      /* EgPart::slot, the enemy's id */
Clock::time_point g_when;
std::set<uint32_t> g_known;             /* ids with a sheet, made or found, or tried in this run */
std::map<uint32_t, Clock::time_point> g_standing;       /* by slot: since when it stands */

struct V3 { float x, y, z; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 Normal(V3 a) { return a * (1.0f / std::sqrt(std::max(Dot(a, a), 1e-30f))); }

/* How the enemy is seen: its middle, the world's axes as the first side has them, and how far the picture reaches across and up from
   (cx, cy) beside the middle, in the world's units */
struct View { V3 mid, front, right, up; float cx = 0, cy = 0, hw = 1, hh = 1, deep = 1; };

/* One capture, over a few frames: all sides small, then all large (each in one frame, so that every side has the same pose), then the sheet
   written by a thread of its own */
struct Job {
    enum Stage { kNone, kProbed, kMeasured, kShot, kWriting } stage = kNone;
    uint32_t slot = 0, id = 0;
    View v;
    int cw = 0, ch = 0;                 /* a large picture's size */
    Vulkan::BufferHandle buf;
    Vulkan::Fence fence;
    Clock::time_point sent, stood;      /* the sheet's copy was asked for; the enemy last stood */
    double probe_ms = 0, shoot_ms = 0;  /* of the frame's time, on the render thread */
    int again = 0;                      /* times drawn again, wider */
    std::shared_ptr<std::atomic<bool>> read;    /* the thread has its copy: the buffer can go */
};
Job g_job;

/* Where a point lands on the game's screen, in the GS's pixels (eg_part.vert: offset + clip / w * scale) */
bool Screen(const EgCamera& c, V3 p, float* x, float* y) {
    float clip[4];
    for (int r = 0; r < 4; ++r) clip[r] = c.vp[0][r] * p.x + c.vp[1][r] * p.y + c.vp[2][r] * p.z + c.vp[3][r];
    if (!(clip[3] > 1e-6f)) return false;
    *x = c.offset[0] + clip[0] / clip[3] * c.scale[0], *y = c.offset[1] + clip[1] / clip[3] * c.scale[1];
    return std::isfinite(*x + *y);
}

Vulkan::ImageHandle Target(uint32_t w, uint32_t h, VkFormat format, VkImageUsageFlags more) {
    auto ci = Vulkan::ImageCreateInfo::render_target(w, h, format);
    ci.usage |= more;
    ci.initial_layout = VK_IMAGE_LAYOUT_GENERAL;
    ci.layout = Vulkan::ImageLayout::General;
    return g_dev->create_image(ci);
}

Vulkan::BufferHandle ReadBack(VkDeviceSize size) {
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::CachedHost;
    bi.size = size;
    return g_dev->create_buffer(bi);
}

/* The view of the first side, from the box the enemy's parts are in and the camera of the fight: up is the axis of the world that goes most
   up or down the game's screen; the first side is the one the camera saw */
bool Frame(const SceneState& s, uint32_t slot, const float lo[3], const float hi[3], View* out) {
    const EgCamera* cam = nullptr;
    for (uint32_t i = 0; i < s.built->draws.size() && !cam; ++i)
        if (FigurePart(s, i, slot)) cam = &s.frame->cams[s.frame->parts[s.built->draws[i].part].p.camera & 63];
    if (!cam) return false;
    View& v = *out;
    v.mid = {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f};
    const float half[3] = {(hi[0] - lo[0]) * 0.5f, (hi[1] - lo[1]) * 0.5f, (hi[2] - lo[2]) * 0.5f};
    const V3 eye = {cam->pos[0] - v.mid.x, cam->pos[1] - v.mid.y, cam->pos[2] - v.mid.z};
    /* How the world's axes run on the game's screen, a short step from the middle (a step of the box's size reached behind the camera
       from a large enemy near it); from a point straight ahead of the camera if the middle is behind it (the camera saw one arm of a
       Gremlin of think000's set 89) */
    const float far = std::sqrt(Dot(eye, eye)), step = far * 0.01f + 0.001f;
    V3 at = v.mid;
    float x0, y0, dx[3] = {}, dy[3] = {};
    if (!Screen(*cam, at, &x0, &y0)) {
        at = V3{cam->pos[0], cam->pos[1], cam->pos[2]} + Normal(V3{cam->vp[0][3], cam->vp[1][3], cam->vp[2][3]}) * far;
        if (!Screen(*cam, at, &x0, &y0)) return false;
    }
    for (int a = 0; a < 3; ++a) {
        V3 p = at;
        (a == 0 ? p.x : a == 1 ? p.y : p.z) += step;
        float x, y;
        if (!Screen(*cam, p, &x, &y)) return false;
        dx[a] = x - x0, dy[a] = y - y0;
    }
    const int u = int(std::max_element(dy, dy + 3, [](float a, float b) { return std::fabs(a) < std::fabs(b); }) - dy);
    v.up = {0, 0, 0};
    (u == 0 ? v.up.x : u == 1 ? v.up.y : v.up.z) = dy[u] < 0 ? 1.0f : -1.0f;        /* (the GS's y goes down) */
    v.front = eye + v.up * -Dot(eye, v.up);
    if (Dot(v.front, v.front) < 1e-8f) v.front = u == 2 ? V3{1, 0, 0} : V3{0, 0, 1};
    v.front = Normal(v.front);
    v.right = Cross(v.up, v.front);
    if (dx[0] * v.right.x + dx[1] * v.right.y + dx[2] * v.right.z < 0) v.right = v.right * -1.0f;      /* as the game's screen has it, not mirrored */
    float flat = 0;
    for (int a = 0; a < 3; ++a) flat += a == u ? 0 : half[a] * half[a];
    flat = std::sqrt(flat);
    const float tall = half[u];
    v.hw = std::max(flat, 0.01f);       /* the box turned any way, seen from a little above: all of it is in */
    v.hh = std::max(tall * std::cos(kPitch) + flat * std::sin(kPitch), 0.01f);
    v.deep = std::sqrt(flat * flat + tall * tall) * 1.1f + 0.01f;
    return true;
}

/* Side k's view: eg_view.vert's matrix, the picture's -1..1 across and down, the reversed depth */
void SideView(const View& v, int k, float m[16]) {
    const float turn = 6.2831853f * float(k) / float(kSides), c = std::cos(turn), sn = std::sin(turn), cp = std::cos(kPitch), sp = std::sin(kPitch);
    const V3 e = v.front * c + v.right * sn, r = v.right * c + v.front * -sn;
    const V3 d = e * cp + v.up * sp, u = v.up * cp + e * -sp;          /* toward the eye; the picture's up */
    const V3 rows[3] = {r * (1 / v.hw), u * (-1 / v.hh), d * (0.5f / v.deep)};
    const float off[3] = {-(Dot(r, v.mid) + v.cx) / v.hw, (Dot(u, v.mid) + v.cy) / v.hh, 0.5f - Dot(rows[2], v.mid)};
    std::memset(m, 0, 16 * sizeof(float));
    for (int a = 0; a < 3; ++a) {
        m[4 * 0 + a] = a == 0 ? rows[0].x : a == 1 ? rows[1].x : rows[2].x;
        m[4 * 1 + a] = a == 0 ? rows[0].y : a == 1 ? rows[1].y : rows[2].y;
        m[4 * 2 + a] = a == 0 ? rows[0].z : a == 1 ? rows[1].z : rows[2].z;
        m[4 * 3 + a] = off[a];
    }
    m[15] = 1;
}

/* The enemy's draws of this picture: [0] the solid ones, [1] the see-through ones (found once: FigurePart is not cheap, and a fight has
   thousands of draws) */
struct Mine { std::vector<uint32_t> draws[2]; };
Mine MineOf(const SceneState& s, uint32_t slot) {
    Mine m;
    for (uint32_t i = 0; i < s.built->draws.size(); ++i)
        for (int pass = 0; pass < 2; ++pass)
            if (FigurePart(s, i, slot, pass == 1)) m.draws[pass].push_back(i);
    return m;
}

/* The enemy's parts as side k sees them: the solid ones, then what is see-through over them (their alpha kept, premultiplied) */
void Parts(Vulkan::CommandBuffer& cmd, const SceneState& s, const Mine& m, const View& v, int k) {
    struct { float view[16]; int32_t test[4]; } push = {};
    SideView(v, k, push.view);
    cmd.set_program(g_program);
    cmd.set_cull_mode(VK_CULL_MODE_NONE);       /* the game draws both faces: a wing is often one sheet */
    Bind(cmd, s.parts);
    for (int pass = 0; pass < 2; ++pass) {
        push.test[0] = pass;
        cmd.push_constants(&push, 0, sizeof push);
        cmd.set_depth_test(true, pass == 0);
        cmd.set_depth_compare(VK_COMPARE_OP_GREATER);
        cmd.set_blend_enable(pass == 1);
        cmd.set_blend_factors(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
        for (const uint32_t i : m.draws[pass]) Issue(cmd, s.parts, s.built->draws[i], i);
    }
}

/* All sides small, in one picture, read back: what they cover tells how large the real ones must be */
bool Probe(const SceneState& s) {
    const auto pic = Target(kRow * kProbe, kRows * kProbe, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    const auto depth = Target(kRow * kProbe, kRows * kProbe, VK_FORMAT_D32_SFLOAT, 0);
    auto buf = ReadBack(VkDeviceSize(kRow * kProbe) * (kRows * kProbe) * 4);
    if (!pic || !depth || !buf) return false;
    const Mine m = MineOf(s, g_job.slot);
    auto cmd = g_dev->request_command_buffer();
    Vulkan::RenderPassInfo rp;
    rp.num_color_attachments = 1;
    rp.color_attachments[0] = &pic->get_view();
    rp.clear_color[0] = {};
    rp.depth_stencil = &depth->get_view();
    rp.clear_attachments = rp.store_attachments = 1;
    rp.op_flags = Vulkan::RENDER_PASS_OP_CLEAR_DEPTH_STENCIL_BIT;
    rp.clear_depth_stencil = {0.0f, 0};
    cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    cmd->begin_render_pass(rp);
    cmd->set_opaque_state();
    for (int k = 0; k < kSides; ++k) {
        const VkViewport vp = {float(k % kRow * kProbe), float(k / kRow * kProbe), float(kProbe), float(kProbe), 0, 1};
        cmd->set_viewport(vp);
        cmd->set_scissor({{k % kRow * kProbe, k / kRow * kProbe}, {uint32_t(kProbe), uint32_t(kProbe)}});
        Parts(*cmd, s, m, g_job.v, k);
    }
    cmd->end_render_pass();
    cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    cmd->copy_image_to_buffer(*buf, *pic, 0, {}, {uint32_t(kRow * kProbe), uint32_t(kRows * kProbe), 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
    g_job.buf = buf;
    g_dev->submit(cmd, &g_job.fence);
    return true;
}

/* How far the view reaches (hw across, hh up), its proportions kept between 1:4 and 4:1, and the cells of about kArea pixels that fit it */
void Cells(float hw, float hh) {
    const float a = std::clamp(hw / hh, 0.25f, 4.0f);
    g_job.v.hw = std::max(hw, hh * a), g_job.v.hh = std::max(hh, hw / a);
    g_job.cw = std::max(8, int(std::lround(std::sqrt(float(kArea) * a) / 8)) * 8);
    g_job.ch = std::max(8, int(std::lround(std::sqrt(float(kArea) / a) / 8)) * 8);
}

/* The small pictures are back: the view is narrowed to what they covered, the large pictures given its proportions */
bool Measure() {
    const int w = kRow * kProbe;
    const uint8_t* px = static_cast<const uint8_t*>(g_dev->map_host_buffer(*g_job.buf, Vulkan::MEMORY_ACCESS_READ_BIT));
    int x0 = kProbe, x1 = -1, y0 = kProbe, y1 = -1;
    for (int y = 0; px && y < kRows * kProbe; ++y)
        for (int x = 0; x < w; ++x)
            if (px[(size_t(y) * w + x) * 4 + 3]) {
                const int cx = x % kProbe, cy = y % kProbe;
                x0 = std::min(x0, cx), x1 = std::max(x1, cx), y0 = std::min(y0, cy), y1 = std::max(y1, cy);
            }
    g_dev->unmap_host_buffer(*g_job.buf, Vulkan::MEMORY_ACCESS_READ_BIT);
    g_job.buf.reset();
    if (x1 < 0) return false;
    /* -1..1 across and down the small picture, a pixel more each way */
    const auto at = [](int p) { return float(p) / float(kProbe) * 2 - 1; };
    const float l = at(x0 - 1), r = at(x1 + 2), t = at(y0 - 1), b = at(y1 + 2);
    View& v = g_job.v;
    const float cx = (l + r) * 0.5f * v.hw, cy = -(t + b) * 0.5f * v.hh;
    float hw = (r - l) * 0.5f * v.hw * kMargin, hh = (b - t) * 0.5f * v.hh * kMargin;
    v.cx += cx, v.cy += cy;
    Cells(hw, hh);
    return true;
}

/* Whether something of the sheet lies on a cell's edge: across (1), up or down (2), or both */
int Edges(const uint8_t* px) {
    const int cw = g_job.cw, ch = g_job.ch, w = kRow * cw;
    const auto on = [&](int x, int y) { return px[(size_t(y) * w + x) * 4 + 3] > 64; };
    int out = 0;
    for (int k = 0; px && k < kSides; ++k) {
        const int x0 = k % kRow * cw, y0 = k / kRow * ch;
        for (int y = 0; y < ch; ++y)
            if (on(x0, y0 + y) || on(x0 + cw - 1, y0 + y)) out |= 1;
        for (int x = 0; x < cw; ++x)
            if (on(x0 + x, y0) || on(x0 + x, y0 + ch - 1)) out |= 2;
    }
    return out;
}

/* Every side large, each drawn twice as large and halved (smooth edges), into a sheet that is read back */
bool Shoot(const SceneState& s) {
    const int cw = g_job.cw, ch = g_job.ch;
    const auto cell = Target(uint32_t(2 * cw), uint32_t(2 * ch), VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    const auto depth = Target(uint32_t(2 * cw), uint32_t(2 * ch), VK_FORMAT_D32_SFLOAT, 0);
    const auto sheet = Target(uint32_t(kRow * cw), uint32_t(kRows * ch), VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    auto buf = ReadBack(VkDeviceSize(kRow * cw) * VkDeviceSize(kRows * ch) * 4);
    if (!cell || !depth || !sheet || !buf) return false;
    const Mine m = MineOf(s, g_job.slot);
    auto cmd = g_dev->request_command_buffer();
    for (int k = 0; k < kSides; ++k) {
        Vulkan::RenderPassInfo rp;
        rp.num_color_attachments = 1;
        rp.color_attachments[0] = &cell->get_view();
        rp.clear_color[0] = {};
        rp.depth_stencil = &depth->get_view();
        rp.clear_attachments = rp.store_attachments = 1;
        rp.op_flags = Vulkan::RENDER_PASS_OP_CLEAR_DEPTH_STENCIL_BIT;
        rp.clear_depth_stencil = {0.0f, 0};
        cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
        cmd->begin_render_pass(rp);
        cmd->set_opaque_state();
        Parts(*cmd, s, m, g_job.v, k);
        cmd->end_render_pass();
        cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
        cmd->blit_image(*sheet, *cell, {k % kRow * cw, k / kRow * ch, 0}, {cw, ch, 1}, {0, 0, 0}, {2 * cw, 2 * ch, 1}, 0, 0, 0, 0, 1, VK_FILTER_LINEAR);
    }
    cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    cmd->copy_image_to_buffer(*buf, *sheet, 0, {}, {uint32_t(kRow * cw), uint32_t(kRows * ch), 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
    g_job.buf = buf;
    g_dev->submit(cmd, &g_job.fence);       /* (before the picture's own: it reads only what that one does not write, the draws' buffers and textures) */
    return true;
}

/* The sheet has come back: a thread copies it out of the buffer, takes the colours out of the dark the halving and the see-through parts
   mixed into them, and writes it */
void Write() {
    const uint8_t* const at = static_cast<const uint8_t*>(g_dev->map_host_buffer(*g_job.buf, Vulkan::MEMORY_ACCESS_READ_BIT));
    const int w = kRow * g_job.cw, h = kRows * g_job.ch;
    const std::string path = book::Path(g_job.id);
    const uint32_t id = g_job.id;
    const int again = g_job.again;
    const double probe = g_job.probe_ms, shoot = g_job.shoot_ms, gpu = std::chrono::duration<double, std::milli>(Clock::now() - g_job.sent).count();
    g_job.read = std::make_shared<std::atomic<bool>>(false);
    std::thread([at, w, h, path, id, again, probe, shoot, gpu, read = g_job.read]() {
        std::vector<uint8_t> px(size_t(w) * h * 4);
        if (at) std::memcpy(px.data(), at, px.size());
        read->store(true);
        for (size_t i = 0; i < px.size(); i += 4)
            if (const uint32_t a = px[i + 3]; a && a < 255)
                for (int k = 0; k < 3; ++k) px[i + k] = uint8_t(std::min(255u, (px[i + k] * 255u + a / 2) / a));
        /* A dark enemy lit a little more (Tiamat's red came out at a mean of 49 of 255, hard to see on the page's dark ground): its mean
           light brought toward kLight, never darker, at most kGain times */
        double sum = 0;
        size_t n = 0;
        for (size_t i = 0; i < px.size(); i += 4)
            if (px[i + 3] > 200) sum += 0.2126 * px[i] + 0.7152 * px[i + 1] + 0.0722 * px[i + 2], ++n;
        if (const float gain = n ? std::clamp(float(kLight * double(n) / std::max(sum, 1.0)), 1.0f, kGain) : 1.0f; gain > 1.0f)
            for (size_t i = 0; i < px.size(); i += 4)
                for (int k = 0; k < 3; ++k) px[i + k] = uint8_t(std::min(255.0f, float(px[i + k]) * gain + 0.5f));
        std::vector<uint8_t> png;
        stbi_write_png_to_func([](void* to, void* data, int size) {
            auto* v = static_cast<std::vector<uint8_t>*>(to);
            v->insert(v->end(), static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
        }, &png, w, h, 4, px.data(), w * 4);
        const std::string tmp = path + ".tmp";
        bool ok = !png.empty() && at;
        if (FILE* f = ok ? std::fopen(tmp.c_str(), "wb") : nullptr) {
            ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
            ok = std::fclose(f) == 0 && ok && std::rename(tmp.c_str(), path.c_str()) == 0;
        } else {
            ok = false;
        }
        std::fprintf(stderr, "[book] enemy %#x seen from %d sides of %dx%d, drawn wider %d times (%.1f and %.1f ms of two frames to draw; back in %.0f ms), %zu KB: %s%s\n",
                     id, kSides, w / kRow, h / kRows, again, probe, shoot, gpu, png.size() / 1024, ok ? "" : "not written, ", path.c_str());
    }).detach();
}

/* The first enemy wanted that has no sheet yet; 0: none */
std::pair<uint32_t, uint32_t> Next() {
    std::lock_guard<std::mutex> l(g_mu);
    if (Clock::now() - g_when > std::chrono::milliseconds(100)) return {0, 0};      /* (else the party chooses no more) */
    for (const auto& w : g_want) {
        if (g_known.count(w.second)) continue;
        const std::string path = book::Path(w.second);
        if (path.empty() || std::filesystem::exists(path)) { g_known.insert(w.second); continue; }
        return w;
    }
    return {0, 0};
}

bool Wanted(uint32_t slot) {
    std::lock_guard<std::mutex> l(g_mu);
    return Clock::now() - g_when <= std::chrono::milliseconds(100) &&
           std::any_of(g_want.begin(), g_want.end(), [&](const std::pair<uint32_t, uint32_t>& w) { return w.first == slot; });
}

/* After each picture, one step of the capture: the small pictures of the first enemy wanted that has no sheet, when they are back the large
   ones (while it stands), when those are back the sheet's writing; then the next */
void Take(Vulkan::CommandBuffer&, const SceneState& s) {
    Job& j = g_job;
    if (j.fence && !j.fence->wait_timeout(0)) return;
    j.fence.reset();
    switch (j.stage) {
    case Job::kProbed:
        if (Measure()) j.stage = Job::kMeasured;
        else j = {};
        break;
    case Job::kShot: {
        int cut = 0;
        if (j.again < kAgain) {
            cut = Edges(static_cast<const uint8_t*>(g_dev->map_host_buffer(*j.buf, Vulkan::MEMORY_ACCESS_READ_BIT)));
            g_dev->unmap_host_buffer(*j.buf, Vulkan::MEMORY_ACCESS_READ_BIT);
        }
        if (cut) {                      /* the next frame, while it still stands: wider where it touched */
            j.buf.reset();
            Cells(j.v.hw * (cut & 1 ? kWider : 1.0f), j.v.hh * (cut & 2 ? kWider : 1.0f));
            ++j.again;
            j.stage = Job::kMeasured;
            return;
        }
        Write();
        j.stage = Job::kWriting;
        return;
    }
    case Job::kWriting:
        if (!j.read->load()) return;
        g_dev->unmap_host_buffer(*j.buf, Vulkan::MEMORY_ACCESS_READ_BIT);
        j = {};
        break;
    default:
        break;
    }
    if (j.stage == Job::kNone) {
        const auto next = Next();
        j.slot = next.first, j.id = next.second;
    }
    WantSides(16, j.slot != 0);     // the parts' places in the world (FigureBox) are only worked out for who asks
    if (!j.slot) return;
    const auto t0 = Clock::now();
    if (j.stage == Job::kMeasured) {
        if (!Wanted(j.slot)) {          /* it moves, or the party no longer chooses: the large pictures wait a while for it to stand again */
            if (t0 - j.stood > std::chrono::seconds(3)) j = {};
            return;
        }
        if (!Shoot(s)) { j = {}; return; }
        j.shoot_ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        j.sent = Clock::now();
        j.stage = Job::kShot;
        return;
    }
    float lo[3], hi[3];
    if (!FigureBox(s, j.slot, lo, hi) || !Frame(s, j.slot, lo, hi, &j.v)) return;
    {
        std::lock_guard<std::mutex> l(g_mu);
        g_known.insert(j.id);
    }
    if (!Probe(s)) { j = {}; return; }
    j.probe_ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    j.stood = Clock::now();
    j.stage = Job::kProbed;
}

}  // namespace

void InitBook(Vulkan::Device& dev) {
    g_dev = &dev;
    Vulkan::ResourceLayout vl, fl;          /* as eg_side.cpp's programs */
    vl.input_mask = 31;
    vl.output_mask = 0xfff;
    vl.sets[0].storage_buffer_mask = 3;
    vl.push_constant_size = fl.push_constant_size = 80;
    fl.input_mask = 0xfff;
    fl.output_mask = 1;
    fl.sets[0].storage_buffer_mask = 2;
    fl.sets[0].sampled_image_mask = 4;
    for (int i = 0; i < 4; ++i) vl.sets[0].meta[i].array_size = fl.sets[0].meta[i].array_size = 1;
    g_program = dev.request_program(dev.request_shader(kViewVert, sizeof kViewVert, &vl), dev.request_shader(kBookFrag, sizeof kBookFrag, &fl));
    warm::Name(g_program, "eg.book");
    g_after = Take;
}

namespace book {

void Want(const HudBattle* b) {
    std::lock_guard<std::mutex> l(g_mu);
    g_want.clear();
    if (!b || b->moves < 0) { g_standing.clear(); return; }
    const auto now = Clock::now();
    for (const HudUnit& u : b->enemy) {
        if (!u.key || u.dead || u.actor < 0 || u.chara <= 0) continue;
        const uint32_t slot = uint32_t(u.actor + 1);
        if (!u.stand) { g_standing.erase(slot); continue; }
        const auto since = g_standing.emplace(slot, now).first->second;
        if (now - since >= std::chrono::milliseconds(400)) g_want.emplace_back(slot, uint32_t(u.chara));      /* (not while it still eases out of a move) */
    }
    g_when = now;
}

std::string Path(uint32_t id) {
    std::string d = pcui::CacheDir();
    if (d.empty()) return d;
    d += "/book";
    std::error_code e;
    std::filesystem::create_directories(d, e);
    char name[16];
    std::snprintf(name, sizeof name, "/%02x.png", id);
    return d + name;
}

}  // namespace book
}  // namespace eg
