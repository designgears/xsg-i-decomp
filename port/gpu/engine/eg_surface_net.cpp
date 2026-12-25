/*
 * The network that enlarges textures, on the graphics card (eg_surface_net.comp): the weights and the sums are those of pcui/sr.cpp, which
 * does it where the card cannot.  A picture of the game's carries a slice of about a millisecond along; what one is worth is measured.
 */
#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#include "../pcui/sr.h"
#include "command_buffer.hpp"
#include "device.hpp"
#include "eg_surface.h"

namespace eg::surface {
namespace {

const uint32_t kFirst[] = {
#include "eg_surface_net_first.comp.inc"
};
const uint32_t kMiddle[] = {
#include "eg_surface_net.comp.inc"
};
const uint32_t kLast[] = {
#include "eg_surface_net_last.comp.inc"
};

constexpr int kBorder = 6;              /* pixels repeated around a picture, as SrUpscale4 */
constexpr double kSlice = 1.0;          /* ms */

struct Layer { int32_t in, out; uint32_t at[4]; };      /* channels; where its weights lie, a row of the 3 x 3 each, and what is added with the slopes: bytes */
struct Request {
    int w = 0, h = 0;                   /* with the border */
    std::vector<uint32_t> px;
    Vulkan::BufferHandle source, result;    /* its group's (g_spaces) */
    Vulkan::Fence fence;
    VkDeviceSize at = 0;                /* its first pixel in them and in g_between */
    const uint32_t* mapped = nullptr;   /* it is done, and lies here */
    bool taken = false;
};
/* What is worked on side by side, layer by layer: a small picture alone would leave the card waiting for each layer */
struct Group { std::vector<std::shared_ptr<Request>> all; size_t layer = 0, next = 0; int row = 0; };
constexpr VkDeviceSize kTogether = 512 * 512;       /* pixels; a larger picture goes alone */
struct Push { int32_t w, h, first, rows; };

Vulkan::Device* g_dev;
Vulkan::Program* g_program[3];
std::vector<Layer> g_layers;
Vulkan::BufferHandle g_weights, g_between[2];
/* Where a group's pictures and results lie, used again: made anew for each group, they cost the draw 2 to 11 ms */
struct Space { Vulkan::BufferHandle source, result; };
std::vector<Space> g_spaces, g_spaces_used;
Space g_large;                          /* for one picture larger than kTogether */
std::deque<std::shared_ptr<Request>> g_sent;    /* all their slices are; the last ones may still be at work */
struct Timed { Vulkan::QueryPoolHandle from, to; double sums; };
std::deque<Timed> g_timed;
double g_slice = 1e8;                   /* multiplications in one: few enough for a slow card, until the first are measured */
uint32_t g_idle;
bool g_on;

std::mutex& g_lock = *new std::mutex;
std::condition_variable& g_done = *new std::condition_variable;
std::deque<std::shared_ptr<Request>>& g_asked = *new std::deque<std::shared_ptr<Request>>;

/* The programs and the buffers are made on a thread of their own (Maker): on the draw thread the programs took 42 to 52 ms each on a PC's
   first start, before the driver's cache had them, and the first buffers about 5 ms each. */
std::atomic<bool> g_compiled{false};
struct Want { VkDeviceSize space = 0, between = 0; };     /* pixels */
Want g_want;
std::vector<std::pair<Space, std::array<Vulkan::BufferHandle, 2>>> g_made;
std::condition_variable& g_make = *new std::condition_variable;

int g_places = std::clamp(int(std::thread::hardware_concurrency()) / 2, 1, 8);
std::condition_variable& g_place = *new std::condition_variable;

float Half(uint16_t h) {
    const uint32_t s = uint32_t(h & 0x8000) << 16, e = h >> 10 & 31, m = h & 1023;
    if (!e) return (s ? -1.0f : 1.0f) * float(m) / 16777216.0f;
    const uint32_t u = s | (e + 112) << 23 | m << 13;
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

/* The file of pcui/sr.cpp: "XSR1", the layers, then for each its weights, what is added, the slopes */
std::vector<float> Weights(const char* path) {
    std::vector<uint8_t> d;
    if (std::FILE* f = std::fopen(path, "rb")) {
        uint8_t b[65536];
        for (size_t n; (n = std::fread(b, 1, sizeof b, f)) > 0;) d.insert(d.end(), b, b + n);
        std::fclose(f);
    }
    int32_t n;
    if (d.size() < 8 || std::memcmp(d.data(), "XSR1", 4)) return {};
    std::memcpy(&n, &d[4], 4);
    if (n < 3 || n > 64 || d.size() < 8 + 12 * size_t(n)) return {};
    size_t from = 8 + 12 * size_t(n);
    std::vector<float> w;
    for (int i = 0; i < n; ++i) {
        int32_t h[3];
        std::memcpy(h, &d[8 + 12 * size_t(i)], 12);
        if (h[0] != (i ? 64 : 3) || h[1] != (i < n - 1 ? 64 : 48) || !h[2] != (i == n - 1)) return {};      /* the shader knows only these */
        const size_t count = size_t(h[1]) * size_t(9 * h[0] + (h[2] ? 2 : 1));
        if (from + 2 * count > d.size()) return {};
        Layer l = {h[0], h[1], {}};
        const size_t row = size_t(3 * h[0]) * size_t(h[1]);
        for (size_t k = 0; k < count; ++k, from += 2) {
            if (k % row == 0) w.resize((w.size() + 63) & ~size_t(63)), l.at[k / row] = uint32_t(w.size() * 4);      /* (uniforms begin at 256 bytes) */
            w.push_back(Half(uint16_t(d[from] | d[from + 1] << 8)));
        }
        if (!h[2]) w.resize(w.size() + size_t(h[1]));
        g_layers.push_back(l);
    }
    return w;
}

Vulkan::BufferHandle Buffer(VkDeviceSize size, Vulkan::BufferDomain domain, const void* data) {
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    bi.domain = domain;
    bi.size = size;
    return g_dev->create_buffer(bi, data);
}

void Measure() {
    while (!g_timed.empty() && g_timed.front().to->is_signalled()) {
        const Timed& t = g_timed.front();
        const double ms = double(t.to->get_timestamp_ticks() - t.from->get_timestamp_ticks()) * double(g_dev->get_gpu_properties().limits.timestampPeriod) * 1e-6;
        static bool late = false;
        if (ms > 4 * kSlice && !late) {     /* once: somebody else had the card */
            late = true;
            g_timed.pop_front();
            continue;
        }
        late = false;
        const double next = t.sums * std::clamp(kSlice / std::max(ms, 0.01), 0.25, 1.5);    /* (one that had less to do says nothing against more) */
        g_slice = std::max(1e7, ms > kSlice ? std::min(g_slice, next) : std::max(g_slice, next));
        g_timed.pop_front();
    }
}

void Barrier(Vulkan::CommandBuffer& cmd) {
    cmd.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
}

/* Some rows of the layer it has come to; how many multiplications that is */
double Slice(Vulkan::CommandBuffer& cmd, Group& g, double left) {
    const Request& r = *g.all[g.next];
    const Layer& l = g_layers[g.layer];
    const bool first = !g.layer, last = g.layer + 1 == g_layers.size();
    const VkDeviceSize n = VkDeviceSize(r.w) * VkDeviceSize(r.h);
    const double row = double(r.w) * 9 * l.in * l.out;
    const int rows = std::min(r.h - g.row, std::max(1, int(left / row / 8)) * 8);
    cmd.set_program(g_program[first ? 0 : last ? 2 : 1]);
    cmd.set_storage_buffer(0, 0, *r.source, r.at * 4, n * 4);
    cmd.set_storage_buffer(0, 1, *g_between[g.layer & 1], r.at * 128, n * 128);
    cmd.set_storage_buffer(0, 2, *g_between[~g.layer & 1], r.at * 128, n * 128);
    for (uint32_t k = 0; k < 4; ++k) cmd.set_uniform_buffer(0, 3 + k, *g_weights, l.at[k], VkDeviceSize(k < 3 ? 3 * l.in : 2) * VkDeviceSize(l.out) * 4);
    const Push p = {r.w, r.h, g.row, rows};
    cmd.push_constants(&p, 0, sizeof p);
    cmd.dispatch(uint32_t(r.w + 7) / 8, uint32_t(rows + 7) / 8, 4);
    g.row += rows;
    if (g.row >= r.h) {
        g.row = 0;
        if (++g.next == g.all.size()) g.next = 0, ++g.layer, Barrier(cmd);
    }
    return row * rows;
}

void Maker(std::vector<Vulkan::DeferredPipelineCompile> pipes) {
    for (const auto& c : pipes) Vulkan::CommandBuffer::build_compute_pipeline(g_dev, c, Vulkan::CommandBuffer::CompileMode::AsyncThread);
    g_compiled = true;
    for (;;) {
        Want w;
        {
            std::unique_lock<std::mutex> l(g_lock);
            g_make.wait(l, [] { return g_want.space || g_want.between; });
            w = g_want;
        }
        std::pair<Space, std::array<Vulkan::BufferHandle, 2>> made;
        if (w.space) made.first = {Buffer(w.space * 4, Vulkan::BufferDomain::Host, nullptr), Buffer(w.space * 64, Vulkan::BufferDomain::CachedHost, nullptr)};
        if (w.between)
            for (auto& b : made.second) b = Buffer(w.between * 128, Vulkan::BufferDomain::Device, nullptr);
        std::lock_guard<std::mutex> l(g_lock);
        g_made.push_back(std::move(made));
        g_want = {};
    }
}

/* Buffers for a group of `sum` pixels at hand; if not, they are asked for and the group waits a picture or two */
bool Have(VkDeviceSize sum) {
    {
        std::lock_guard<std::mutex> l(g_lock);
        for (auto& [sp, between] : g_made) {
            if (sp.result) {
                if (sp.result->get_create_info().size == kTogether * 64) g_spaces.push_back(std::move(sp));
                else g_large = std::move(sp);
            }
            if (between[0]) g_between[0] = std::move(between[0]), g_between[1] = std::move(between[1]);
        }
        g_made.clear();
    }
    const bool space = sum > kTogether ? g_large.result && g_large.result->get_create_info().size >= sum * 64 : !g_spaces.empty();
    const bool between = g_between[0] && g_between[0]->get_create_info().size >= sum * 128;
    if (space && between) return true;
    std::lock_guard<std::mutex> l(g_lock);
    if (!g_want.space && !g_want.between) {
        g_want = {space ? 0 : std::max(sum, kTogether), between ? 0 : std::max(sum, kTogether)};
        g_make.notify_one();
    }
    return false;
}

}  // namespace

bool NetStart(Vulkan::Device& dev, const char* weights) {
    g_dev = &dev;
    if (dev.get_gpu_properties().deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU || dev.get_gpu_properties().limits.maxUniformBufferRange < 3 * 64 * 64 * 4) return false;
    const auto w = Weights(weights);
    if (w.empty()) return false;
    g_weights = Buffer(w.size() * 4, Vulkan::BufferDomain::Device, w.data());
    Vulkan::ResourceLayout l;
    l.sets[0].storage_buffer_mask = 7;
    l.sets[0].uniform_buffer_mask = 0x78;
    l.push_constant_size = sizeof(Push);
    for (int i = 0; i < 7; ++i) l.sets[0].meta[i].array_size = 1;
    g_program[0] = dev.request_program(dev.request_shader(kFirst, sizeof kFirst, &l));
    g_program[1] = dev.request_program(dev.request_shader(kMiddle, sizeof kMiddle, &l));
    g_program[2] = dev.request_program(dev.request_shader(kLast, sizeof kLast, &l));
    if (!(g_on = g_weights && g_program[0] && g_program[1] && g_program[2])) return false;
    std::vector<Vulkan::DeferredPipelineCompile> pipes(3);
    auto cmd = dev.request_command_buffer();
    for (int i = 0; i < 3; ++i) cmd->set_program(g_program[i]), cmd->extract_pipeline_state(pipes[size_t(i)]);
    dev.submit_discard(cmd);
    std::thread(Maker, std::move(pipes)).detach();
    return true;
}

void NetTick() {
    if (!g_on || !g_compiled) return;
    Measure();
    for (size_t i = 0; i < g_sent.size();) {
        Request& r = *g_sent[i];
        const uint32_t* p = r.mapped;
        if (!p) {
            if (!r.fence->wait_timeout(0)) break;
            p = static_cast<const uint32_t*>(g_dev->map_host_buffer(*r.result, Vulkan::MEMORY_ACCESS_READ_BIT)) + r.at * 16;
        }
        std::lock_guard<std::mutex> l(g_lock);
        if (!r.mapped) r.mapped = p, g_done.notify_all();
        if (r.taken) g_sent.erase(g_sent.begin() + ptrdiff_t(i));
        else ++i;
    }
    static Group now;
    for (size_t i = 0; i < g_spaces_used.size();) {
        const Vulkan::Buffer* const b = g_spaces_used[i].result.get();
        const auto in = [b](const std::shared_ptr<Request>& r) { return r->result.get() == b; };
        if (std::any_of(g_sent.begin(), g_sent.end(), in) || std::any_of(now.all.begin(), now.all.end(), in)) {
            ++i;
            continue;
        }
        if (b->get_create_info().size == kTogether * 64) g_spaces.push_back(std::move(g_spaces_used[i]));
        g_spaces_used[i] = std::move(g_spaces_used.back());
        g_spaces_used.pop_back();
    }
    Vulkan::CommandBufferHandle cmd;
    std::vector<std::shared_ptr<Request>> ended;
    Vulkan::QueryPoolHandle from;
    double left = g_slice, sums = 0;
    while (left > 0) {
        if (now.all.empty()) {
            VkDeviceSize sum = 0;
            size_t count = 0;
            const auto size = [](const Request& r) { return (VkDeviceSize(r.w) * VkDeviceSize(r.h) + 63) & ~VkDeviceSize(63); };    /* (256 bytes: any card's alignment of a binding) */
            {
                std::lock_guard<std::mutex> l(g_lock);
                for (; count < g_asked.size() && !(sum && sum + size(*g_asked[count]) > kTogether); ++count) sum += size(*g_asked[count]);
            }
            if (!count || !Have(sum)) break;
            {
                std::lock_guard<std::mutex> l(g_lock);      /* (Upscale only adds at the back) */
                for (sum = 0; count--;) {
                    g_asked.front()->at = sum, sum += size(*g_asked.front());
                    now.all.push_back(std::move(g_asked.front()));
                    g_asked.pop_front();
                }
            }
            Space sp;
            if (sum > kTogether) {      /* (one large picture alone) */
                sp = std::move(g_large);
            } else {
                sp = std::move(g_spaces.back());
                g_spaces.pop_back();
            }
            auto* const to = static_cast<uint32_t*>(g_dev->map_host_buffer(*sp.source, Vulkan::MEMORY_ACCESS_WRITE_BIT));
            for (auto& r : now.all) std::copy(r->px.begin(), r->px.end(), to + r->at), r->px = {}, r->source = sp.source, r->result = sp.result;
            g_dev->unmap_host_buffer(*sp.source, Vulkan::MEMORY_ACCESS_WRITE_BIT);
            g_spaces_used.push_back(std::move(sp));
        }
        if (!cmd) {
            cmd = g_dev->request_command_buffer();
            from = cmd->write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
            Barrier(*cmd);              /* (the slice before may still be writing) */
        }
        const double did = Slice(*cmd, now, left);
        left -= did, sums += did;
        if (now.layer == g_layers.size()) {
            /* The last layer wrote on the card, a copy brings it over: written by the shader straight into the processor's memory, a slice
               took 30 to 100 times as long as its sums say. */
            cmd->barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            std::vector<VkBufferCopy> copies;
            for (auto& r : now.all) copies.push_back({r->at * 128, r->at * 64, VkDeviceSize(r->w) * VkDeviceSize(r->h) * 64});
            cmd->copy_buffer(*now.all[0]->result, *g_between[g_layers.size() & 1], copies.data(), copies.size());
            cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, 0, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, 0);
            for (auto& r : now.all) ended.push_back(std::move(r));
            now = {};
        }
    }
    if (!cmd) {
        if (++g_idle == 600) g_between[0].reset(), g_between[1].reset(), g_spaces.clear(), g_large = {};
        return;
    }
    g_idle = 0;
    cmd->barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT,
                 VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_HOST_READ_BIT);     /* (without it the second time stamp does not wait either) */
    auto to = cmd->write_timestamp(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT);
    if (from && to) g_timed.push_back({std::move(from), std::move(to), sums});
    Vulkan::Fence fence;
    g_dev->submit(cmd, ended.empty() ? nullptr : &fence);
    for (auto& r : ended) r->fence = fence, g_sent.push_back(std::move(r));
}

void Enter() {
    std::unique_lock<std::mutex> l(g_lock);
    g_place.wait(l, [] { return g_places > 0; });
    --g_places;
}
void Leave() {
    std::lock_guard<std::mutex> l(g_lock);
    ++g_places;
    g_place.notify_one();
}

std::vector<uint32_t> Upscale(const std::vector<uint32_t>& px, int w, int h) {
    /* 128 bytes a pixel between the layers, in one binding: 1024 x 1024 with its border is past the 2^27 some cards allow, and buffers
       that cannot be made would hold the queue's first forever */
    const VkDeviceSize between = VkDeviceSize(w + 2 * kBorder) * VkDeviceSize(h + 2 * kBorder) * 128;
    if (!g_on || between > g_dev->get_gpu_properties().limits.maxStorageBufferRange) return pcui::SrUpscale4(px, w, h);
    auto r = std::make_shared<Request>();
    r->w = w + 2 * kBorder, r->h = h + 2 * kBorder;
    r->px.resize(size_t(r->w) * size_t(r->h));
    for (int y = 0; y < r->h; ++y)
        for (int x = 0; x < r->w; ++x) r->px[size_t(y) * size_t(r->w) + size_t(x)] = px[size_t(std::clamp(y - kBorder, 0, h - 1)) * size_t(w) + size_t(std::clamp(x - kBorder, 0, w - 1))];
    Leave();
    {
        std::unique_lock<std::mutex> l(g_lock);
        g_asked.push_back(r);
        g_done.wait(l, [&] { return r->mapped != nullptr; });
    }
    /* taken out before a place is waited for: until then the group's buffers cannot be used again */
    std::vector<uint32_t> out(size_t(w) * size_t(h) * 16);
    for (int y = 0; y < 4 * h; ++y) std::memcpy(&out[size_t(y) * size_t(4 * w)], r->mapped + size_t(y + 4 * kBorder) * size_t(4 * r->w) + 4 * kBorder, size_t(4 * w) * 4);
    {
        std::lock_guard<std::mutex> l(g_lock);
        r->taken = true;
    }
    Enter();
    return out;
}

}  // namespace eg::surface
