#include "eg_warm.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "../menu/cfg.h"
#include "command_buffer.hpp"
#include "eg_fixed.h"
#include "thread_id.hpp"

namespace eg::warm {
namespace {

/* A line of the list: "G name rp=… col=… ds=… st=… sc=… bc=… in=… vb=…" (a draw's) or "C name st=… sc=…"
 * (a dispatch's), numbers in hex.  name: the program's (Name), or "?" and the hashes of its shaders.  The runs that make
 * it also write h=, the pipeline's hash, which port/tools/pipelines_list.py leaves out: it changes with every change of a
 * shader, while the entry, which takes its program by name, stays good (the state is all the C++'s: layouts, attributes,
 * constants).  rp: the render pass (Granite's hash); col, ds: the formats of the colour and depth attachments, each
 * with 1 when it was transient and (col) its swapchain layout; st: the static state's four words; sc: the
 * specialisation constants' masks and values; bc: the blend constants' bits; in: the vertex attributes
 * (location, binding, format, offset), vb: their bindings (binding, stride, rate).  k: what the cards it was met on lacked
 * (Kind's bits, all of them lacked these), when not nothing; such an entry is made ahead only on a card that lacks them too. */
const char* const kList[] = {
#include "eg_warm_list.inc"
    nullptr};

std::mutex g_lock;
std::unordered_map<const Vulkan::Program*, std::string> g_names;
FILE* g_seen;
std::set<Util::Hash> g_written;
uint32_t g_kind;

/* What of the optional features that change pipelines a card lacks: 1, blending set while drawing (eg_fixed.h), so the parts and
 * prims have a pipeline for each mix; 2, dual-source blending (eg_prim.cpp), so some prims are two draws. */
uint32_t Kind(Vulkan::Device& dev) {
    return (FixedState::Can(dev) ? 0u : 1u) | (dev.get_device_features().enabled_features.dualSrcBlend ? 0u : 2u);
}

std::string Hex(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "%llx", static_cast<unsigned long long>(v));
    return b;
}
std::string Join(const std::vector<uint64_t>& v, char sep = '.') {
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) s += (i ? std::string(1, sep) : "") + Hex(v[i]);
    return s;
}
uint32_t Bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

std::string Describe(const Vulkan::DeferredPipelineCompile& c, const Vulkan::ImageView* const* att) {
    const auto it = g_names.find(c.program);
    std::string name = it != g_names.end() ? it->second : "?";   // (unnamed, as paraLLEl-GS's: by its shaders, whose hashes are those of their code)
    if (name == "?")
        for (auto stage : {Vulkan::ShaderStage::Compute, Vulkan::ShaderStage::Vertex, Vulkan::ShaderStage::Fragment})
            if (const Vulkan::Shader* sh = c.program->get_shader(stage)) name += (name.size() > 1 ? "." : "") + Hex(sh->get_hash());
    const Vulkan::PotentialState& p = c.potential_static_state;
    std::vector<uint64_t> sc = {p.spec_constant_mask, p.internal_spec_constant_mask};
    for (uint32_t v : p.spec_constants) sc.push_back(v);
    const uint32_t* w = c.static_state.words;
    const std::string st = Join({w[0], w[1], w[2], w[3]});
    const std::string kind = g_kind ? " k=" + Hex(g_kind) : "";
    if (!att) return "C " + name + " h=" + Hex(c.hash) + " st=" + st + " sc=" + Join(sc) + kind;
    const Vulkan::RenderPass& rp = *c.compatible_render_pass;
    if (rp.get_num_subpasses() != 1) return "# " + name + ": a render pass of several subpasses, not in the list";
    const unsigned n = rp.get_num_color_attachments(0);
    std::vector<std::string> col;
    for (unsigned i = 0; i < n; ++i) {
        const Vulkan::Image& img = att[i]->get_image();
        col.push_back(Join({att[i]->get_format(), img.get_create_info().domain == Vulkan::ImageDomain::Transient, uint64_t(img.get_swapchain_layout())}));
    }
    std::string ds = "0.0";
    if (rp.has_depth(0) || rp.has_stencil(0))
        ds = Join({att[n]->get_format(), att[n]->get_image().get_create_info().domain == Vulkan::ImageDomain::Transient});
    std::string in, vb;
    uint32_t vbos = 0;
    Util::for_each_bit(c.layout->get_resource_layout().attribute_mask, [&](uint32_t bit) {
        const Vulkan::VertexAttribState& a = c.attribs[bit];
        in += (in.empty() ? "" : ",") + Join({bit, a.binding, uint64_t(a.format), a.offset});
        vbos |= 1u << a.binding;
    });
    Util::for_each_bit(vbos, [&](uint32_t bit) { vb += (vb.empty() ? "" : ",") + Join({bit, c.strides[bit], uint64_t(c.input_rates[bit])}); });
    std::string cols;
    for (const std::string& s : col) cols += (cols.empty() ? "" : ",") + s;
    return "G " + name + " h=" + Hex(c.hash) + " rp=" + Hex(rp.get_hash()) + " col=" + cols + " ds=" + ds +
           " st=" + st + " sc=" + Join(sc) +
           " bc=" + Join({Bits(p.blend_constants[0]), Bits(p.blend_constants[1]), Bits(p.blend_constants[2]), Bits(p.blend_constants[3])}) +
           " in=" + in + " vb=" + vb + kind;
}

void Seen(const Vulkan::DeferredPipelineCompile& c, const Vulkan::ImageView* const* att) {
    std::lock_guard<std::mutex> l(g_lock);
    if (!g_written.insert(c.hash).second) return;
    std::fprintf(g_seen, "%s\n", Describe(c, att).c_str());
    std::fflush(g_seen);
}

/* One line of the list, read */
struct Entry {
    bool draw = false;
    std::string name;
    std::map<std::string, std::vector<std::vector<uint64_t>>> f;     // key: its values, each a group of numbers
    uint64_t One(const char* k, size_t i = 0, size_t j = 0) const {
        const auto it = f.find(k);
        return it != f.end() && i < it->second.size() && j < it->second[i].size() ? it->second[i][j] : 0;
    }
    const std::vector<std::vector<uint64_t>>& All(const char* k) const {
        static const std::vector<std::vector<uint64_t>> none;
        const auto it = f.find(k);
        return it != f.end() ? it->second : none;
    }
};
bool Read(const char* line, Entry* e) {
    if (line[0] != 'G' && line[0] != 'C') return false;
    e->draw = line[0] == 'G';
    const char* s = line + 1;
    auto word = [&]() {
        while (*s == ' ') ++s;
        const char* b = s;
        while (*s && *s != ' ') ++s;
        return std::string(b, s);
    };
    e->name = word();
    for (std::string w = word(); !w.empty(); w = word()) {
        const size_t eq = w.find('=');
        if (eq == std::string::npos) return false;
        auto& groups = e->f[w.substr(0, eq)];
        for (const char* p = w.c_str() + eq + 1; *p;) {
            groups.emplace_back();
            for (char* end; *p && *p != ','; p = *end == '.' ? end + 1 : end) {
                groups.back().push_back(std::strtoull(p, &end, 16));
                if (end == p) return false;
            }
            if (*p == ',') ++p;
        }
    }
    return true;
}

void Restore(Vulkan::CommandBuffer& cmd, const Entry& e) {
    Vulkan::CommandBufferSavedState saved = {};
    saved.flags = Vulkan::COMMAND_BUFFER_SAVED_RENDER_STATE_BIT;
    for (int i = 0; i < 4; ++i) saved.static_state.words[i] = uint32_t(e.One("st", 0, size_t(i)));
    Vulkan::PotentialState& p = saved.potential_static_state;
    p.spec_constant_mask = uint8_t(e.One("sc", 0, 0)), p.internal_spec_constant_mask = uint8_t(e.One("sc", 0, 1));
    for (size_t i = 0; i < Vulkan::VULKAN_NUM_TOTAL_SPEC_CONSTANTS; ++i) p.spec_constants[i] = uint32_t(e.One("sc", 0, 2 + i));
    for (size_t i = 0; i < 4; ++i) {
        const uint32_t u = uint32_t(e.One("bc", 0, i));
        std::memcpy(&p.blend_constants[i], &u, 4);
    }
    cmd.restore_state(saved);
}

}  // namespace

void Name(const Vulkan::Program* p, const char* name) {
    std::lock_guard<std::mutex> l(g_lock);
    g_names[p] = name;
}

void Start(Vulkan::Device& dev, bool engine, bool gs) {
    g_kind = Kind(dev);
    if (const char* f = xsgcfg::CStr("debug.pipelines_seen")) {     // (nothing is made ahead then: what play meets is written down)
        if ((g_seen = std::fopen(f, "a"))) Vulkan::xsg_pipeline_made = Seen;
        return;
    }
    std::map<std::string, Vulkan::Program*> by;
    for (const auto& [p, n] : g_names) by[n] = const_cast<Vulkan::Program*>(p);
    auto todo = std::make_shared<std::vector<Vulkan::DeferredPipelineCompile>>();
    std::map<std::pair<uint64_t, bool>, Vulkan::ImageHandle> images;
    auto image = [&](uint64_t format, bool lazy) -> const Vulkan::ImageView* {     // (none: not one this card draws to)
        Vulkan::ImageHandle& img = images[{format, lazy}];
        if (!img) img = dev.create_image((lazy ? Vulkan::ImageCreateInfo::transient_render_target : Vulkan::ImageCreateInfo::render_target)(8, 8, VkFormat(format)));
        return img ? &img->get_view() : nullptr;
    };
    Vulkan::BufferCreateInfo bi = {};
    bi.domain = Vulkan::BufferDomain::Device, bi.size = 256, bi.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    const Vulkan::BufferHandle vertices = dev.create_buffer(bi);
    unsigned other = 0, gone = 0;      // not for this card or these settings; of shaders this build no longer has
    auto cmd = dev.request_command_buffer();
    for (const char* const* l = kList; *l; ++l) {
        Entry e;
        if (!Read(*l, &e)) continue;
        Vulkan::Program* prog = nullptr;
        if (e.name[0] == '?' && gs) {
            Vulkan::Shader* sh[2] = {};
            int n = 0;
            for (const char* p = e.name.c_str() + 1; *p && n < 2; ++n) {
                char* end;
                sh[n] = dev.request_shader_by_hash(std::strtoull(p, &end, 16));
                p = *end == '.' ? end + 1 : end;
            }
            if (sh[0] && (n == 1 || sh[1])) prog = n == 1 ? dev.request_program(sh[0]) : dev.request_program(sh[0], sh[1]);
            else ++gone;      // (port/tools/pipelines_check.py stops a release build on these)
        } else if (const auto it = by.find(e.name); it != by.end() && (engine || e.name.rfind("eg.", 0) != 0)) {
            prog = it->second;
        }
        if (!prog) continue;
        /* An entry met only on cards without a feature this card has is not one it meets.  Most of the list was met on a card with every
           feature: of those, a pipeline that leaves blending to the command buffer is not even allowed on a card without that feature. */
        Vulkan::PipelineState st = {};
        st.words[2] = uint32_t(e.One("st", 0, 2));
        if ((g_kind & e.One("k")) != e.One("k") || (st.state.xsg_dynamic && (g_kind & 1))) {
            ++other;
            continue;
        }
        Vulkan::DeferredPipelineCompile c;
        if (!e.draw) {
            cmd->set_program(prog);
            Restore(*cmd, e);
            cmd->extract_pipeline_state(c);
        } else {
            bool made = true;
            Vulkan::RenderPassInfo rp;
            for (const auto& a : e.All("col")) {
                if (a.size() < 3 || rp.num_color_attachments == Vulkan::VULKAN_NUM_ATTACHMENTS) break;
                made &= a[2] == 0;      // (a swapchain's can't be made up)
                made &= (rp.color_attachments[rp.num_color_attachments++] = image(a[0], a[1])) != nullptr;
            }
            if (e.One("ds")) made &= (rp.depth_stencil = image(e.One("ds"), e.One("ds", 0, 1))) != nullptr;
            if (!made || (!rp.num_color_attachments && !rp.depth_stencil)) {
                ++other;
                continue;
            }
            cmd->begin_render_pass(rp);
            cmd->set_program(prog);
            Restore(*cmd, e);
            for (const auto& a : e.All("in"))
                if (a.size() == 4) cmd->set_vertex_attrib(uint32_t(a[0]), uint32_t(a[1]), VkFormat(a[2]), a[3]);
            for (const auto& b : e.All("vb"))
                if (b.size() == 3) cmd->set_vertex_binding(uint32_t(b[0]), *vertices, 0, b[1], VkVertexInputRate(b[2]));
            cmd->extract_pipeline_state(c);
            cmd->end_render_pass();
            if (c.compatible_render_pass->get_hash() != e.One("rp")) {
                ++other;
                continue;
            }
        }
        todo->push_back(c);
    }
    dev.submit_discard(cmd);
    if (todo->empty()) return;
    std::thread([d = &dev, todo, other, gone] {
        Util::register_thread_index(0);   // (it records nothing: only so that Granite does not complain)
        const auto t0 = std::chrono::steady_clock::now();
        for (const auto& c : *todo) {
            const auto how = Vulkan::CommandBuffer::CompileMode::AsyncThread;
            if (c.program->get_shader(Vulkan::ShaderStage::Compute)) Vulkan::CommandBuffer::build_compute_pipeline(d, c, how);
            else Vulkan::CommandBuffer::build_graphics_pipeline(d, c, how);
        }
        std::fprintf(stderr, "[pipelines] %zu made ahead in %.0f ms (%u of the list for another card or settings; %u of shaders no longer here)\n", todo->size(),
                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), other, gone);
    }).detach();
}

}  // namespace eg::warm
