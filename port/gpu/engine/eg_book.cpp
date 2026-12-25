#include "eg_book.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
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

using book::kCell;
using book::kRow;
using book::kSides;
constexpr int kTwice = 2 * kCell;       /* each side is drawn twice as large and halved: smooth edges */
constexpr float kPitch = 0.21f;         /* the view looks down this much (radians, 12 degrees), as one stands before it */

Vulkan::Device* g_dev;
Vulkan::Program* g_program;

using Clock = std::chrono::steady_clock;
std::mutex g_mu;                        /* g_want, g_when, g_known */
std::vector<std::pair<uint32_t, uint32_t>> g_want;      /* EgPart::slot, the enemy's id */
Clock::time_point g_when;
std::set<uint32_t> g_known;             /* ids with a sheet, made or found, or tried in this run */
struct Taking { uint32_t id = 0; Vulkan::BufferHandle buf; Vulkan::Fence fence; };
Taking g_taking;

struct V3 { float x, y, z; };
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 Normal(V3 a) { return a * (1.0f / std::sqrt(std::max(Dot(a, a), 1e-30f))); }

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

/* The sheet has come back: it is written on a thread of its own, the colours taken out of the dark the halving mixed into the edges */
void Write() {
    const size_t n = size_t(kRow) * kCell * size_t((kSides + kRow - 1) / kRow) * kCell;
    std::vector<uint8_t> px(n * 4);
    if (const void* const at = g_dev->map_host_buffer(*g_taking.buf, Vulkan::MEMORY_ACCESS_READ_BIT)) std::memcpy(px.data(), at, px.size());
    g_dev->unmap_host_buffer(*g_taking.buf, Vulkan::MEMORY_ACCESS_READ_BIT);
    const std::string path = book::Path(g_taking.id);
    const uint32_t id = g_taking.id;
    g_taking = {};
    std::thread([px = std::move(px), path, id]() mutable {
        for (size_t i = 0; i < px.size(); i += 4)
            if (const uint32_t a = px[i + 3]; a && a < 255)
                for (int k = 0; k < 3; ++k) px[i + k] = uint8_t(std::min(255u, (px[i + k] * 255u + a / 2) / a));
        std::vector<uint8_t> png;
        const int w = kRow * kCell, h = int(px.size() / 4) / w;
        stbi_write_png_to_func([](void* to, void* data, int size) {
            auto* v = static_cast<std::vector<uint8_t>*>(to);
            v->insert(v->end(), static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
        }, &png, w, h, 4, px.data(), w * 4);
        const std::string tmp = path + ".tmp";
        bool ok = !png.empty();
        if (FILE* f = ok ? std::fopen(tmp.c_str(), "wb") : nullptr) {
            ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
            ok = std::fclose(f) == 0 && ok && std::rename(tmp.c_str(), path.c_str()) == 0;
        } else {
            ok = false;
        }
        std::fprintf(stderr, "[book] enemy %#x seen from %d sides: %s%s\n", id, kSides, ok ? "" : "not written, ", path.c_str());
    }).detach();
}

/* Enemy `id` from every side, into a sheet that is read back */
void Draw(const SceneState& s, uint32_t slot, uint32_t id, const float lo[3], const float hi[3]) {
    const EgCamera* cam = nullptr;
    for (uint32_t i = 0; i < s.built->draws.size() && !cam; ++i)
        if (FigurePart(s, i, slot)) cam = &s.frame->cams[s.frame->parts[s.built->draws[i].part].p.camera & 63];
    if (!cam) return;
    const V3 mid = {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f};
    const float half[3] = {(hi[0] - lo[0]) * 0.5f, (hi[1] - lo[1]) * 0.5f, (hi[2] - lo[2]) * 0.5f};
    /* Up is the axis of the world that goes most up or down the game's screen; the first side is the one its camera saw */
    const float step = std::max({half[0], half[1], half[2], 0.01f});
    float x0, y0, dx[3] = {}, dy[3] = {};
    if (!Screen(*cam, mid, &x0, &y0)) return;
    for (int a = 0; a < 3; ++a) {
        V3 p = mid;
        (a == 0 ? p.x : a == 1 ? p.y : p.z) += step;
        float x, y;
        if (!Screen(*cam, p, &x, &y)) return;
        dx[a] = x - x0, dy[a] = y - y0;
    }
    const int v = int(std::max_element(dy, dy + 3, [](float a, float b) { return std::fabs(a) < std::fabs(b); }) - dy);
    V3 up = {0, 0, 0};
    (v == 0 ? up.x : v == 1 ? up.y : up.z) = dy[v] < 0 ? 1.0f : -1.0f;        /* (the GS's y goes down) */
    const V3 eye = {cam->pos[0] - mid.x, cam->pos[1] - mid.y, cam->pos[2] - mid.z};
    V3 front = eye + up * -Dot(eye, up);
    if (Dot(front, front) < 1e-8f) front = v == 2 ? V3{1, 0, 0} : V3{0, 0, 1};
    front = Normal(front);
    V3 right = Cross(up, front);
    if (dx[0] * right.x + dx[1] * right.y + dx[2] * right.z < 0) right = right * -1.0f;      /* as the game's screen has it, not mirrored */
    float flat = 0;
    for (int a = 0; a < 3; ++a) flat += a == v ? 0 : half[a] * half[a];
    flat = std::sqrt(flat);
    const float tall = half[v], cp = std::cos(kPitch), sp = std::sin(kPitch);
    const float size = std::max(flat, tall * cp + flat * sp) * 1.06f, deep = std::sqrt(flat * flat + tall * tall) * 1.1f + 0.01f;

    const int rows = (kSides + kRow - 1) / kRow;
    const auto cell = Target(kTwice, kTwice, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    const auto depth = Target(kTwice, kTwice, VK_FORMAT_D32_SFLOAT, 0);
    const auto sheet = Target(uint32_t(kRow * kCell), uint32_t(rows * kCell), VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::CachedHost;
    bi.size = VkDeviceSize(kRow * kCell) * VkDeviceSize(rows * kCell) * 4;
    auto buf = g_dev->create_buffer(bi);
    if (!cell || !depth || !sheet || !buf) return;

    auto cmd = g_dev->request_command_buffer();
    for (int k = 0; k < kSides; ++k) {
        const float turn = 6.2831853f * float(k) / float(kSides), c = std::cos(turn), sn = std::sin(turn);
        const V3 e = front * c + right * sn, r = right * c + front * -sn;
        const V3 d = e * cp + up * sp, u = up * cp + e * -sp;          /* toward the eye; the picture's up */
        const V3 rows3[3] = {r * (1 / size), u * (-1 / size), d * (0.5f / deep)};
        const float off[3] = {-Dot(rows3[0], mid), -Dot(rows3[1], mid), 0.5f - Dot(rows3[2], mid)};
        struct { float view[16]; int32_t test[4]; } push = {};
        for (int a = 0; a < 3; ++a) {
            push.view[4 * 0 + a] = a == 0 ? rows3[0].x : a == 1 ? rows3[1].x : rows3[2].x;
            push.view[4 * 1 + a] = a == 0 ? rows3[0].y : a == 1 ? rows3[1].y : rows3[2].y;
            push.view[4 * 2 + a] = a == 0 ? rows3[0].z : a == 1 ? rows3[1].z : rows3[2].z;
            push.view[4 * 3 + a] = off[a];
        }
        push.view[15] = 1;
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
        cmd->set_depth_test(true, true);
        cmd->set_depth_compare(VK_COMPARE_OP_GREATER);
        cmd->set_program(g_program);
        Bind(*cmd, s.parts);
        cmd->push_constants(&push, 0, sizeof push);
        for (uint32_t i = 0; i < s.built->draws.size(); ++i)
            if (FigurePart(s, i, slot)) Issue(*cmd, s.parts, s.built->draws[i], i);
        cmd->end_render_pass();
        cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
        cmd->blit_image(*sheet, *cell, {k % kRow * kCell, k / kRow * kCell, 0}, {kCell, kCell, 1}, {0, 0, 0}, {kTwice, kTwice, 1}, 0, 0, 0, 0, 1, VK_FILTER_LINEAR);
    }
    cmd->barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    cmd->copy_image_to_buffer(*buf, *sheet, 0, {}, {uint32_t(kRow * kCell), uint32_t(rows * kCell), 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
    g_taking.id = id, g_taking.buf = buf;
    g_dev->submit(cmd, &g_taking.fence);       /* (before the picture's own: it reads only what that one does not write, the draws' buffers and textures) */
}

/* After each picture: a sheet that has come back is written; else the first enemy wanted that has none is drawn, if it is in this picture */
void Take(Vulkan::CommandBuffer&, const SceneState& s) {
    if (g_taking.fence) {
        if (!g_taking.fence->wait_timeout(0)) return;
        Write();
    }
    std::pair<uint32_t, uint32_t> next = {0, 0};
    {
        std::lock_guard<std::mutex> l(g_mu);
        if (Clock::now() - g_when <= std::chrono::milliseconds(100))        /* (else the party chooses no more) */
            for (const auto& w : g_want)
                if (!g_known.count(w.second)) { next = w; break; }
        if (next.first) {
            const std::string path = book::Path(next.second);
            if (path.empty() || std::filesystem::exists(path)) g_known.insert(next.second), next = {0, 0};
        }
    }
    WantSides(16, next.first != 0);     // the parts' places in the world (FigureBox) are only worked out for who asks
    if (!next.first) return;
    float lo[3], hi[3];
    if (!FigureBox(s, next.first, lo, hi)) return;
    {
        std::lock_guard<std::mutex> l(g_mu);
        g_known.insert(next.second);
    }
    Draw(s, next.first, next.second, lo, hi);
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
    if (!b || b->moves < 0) return;
    for (const HudUnit& u : b->enemy)
        if (u.key && !u.dead && u.actor >= 0 && u.chara > 0) g_want.emplace_back(uint32_t(u.actor + 1), uint32_t(u.chara));
    g_when = Clock::now();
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
