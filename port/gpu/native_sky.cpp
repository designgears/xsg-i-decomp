/*
 * xsg-gpu native renderer: the programs of the skies (native_sky.h); what they draw with is sky.cpp's.
 */
#include "native_sky.h"

#include "device.hpp"

namespace xsgsky {
namespace {

const uint32_t kVert[] = {
#include "native_sky.vert.inc"
};
const uint32_t kFrag[] = {
#include "native_sky.frag.inc"
};
const uint32_t kFragLate[] = {
#include "native_sky_late.frag.inc"
};
const uint32_t kVertMid[] = {
#include "native_sky_mid.vert.inc"
};
const uint32_t kFragMid[] = {
#include "native_sky_mid.frag.inc"
};
const uint32_t kFragLateMid[] = {
#include "native_sky_late_mid.frag.inc"
};

Vulkan::Device* g_dev;
Vulkan::Program* g_prog[2][2];      // [in between][late]

Vulkan::Program* Program(const uint32_t* vert, size_t vn, const uint32_t* frag, size_t fn, bool mid, bool late) {
    Vulkan::ResourceLayout vl, fl;      // native.cpp InitResources, MidInit
    vl.input_mask = 15;
    vl.sets[0].storage_buffer_mask = 1 | 32 | (mid ? 256 | 512 : 0);
    vl.sets[1].uniform_buffer_mask = 8;
    vl.push_constant_size = mid ? 28 : 24;
    fl.output_mask = 7;
    fl.sets[0].storage_buffer_mask = 16 | 32;
    fl.sets[0].sampled_image_mask = 2;
    fl.sets[0].storage_image_mask = late ? 64 | 128 : 0;
    fl.sets[1].sampled_image_mask = 1 | 2 | 4 | 16;
    fl.sets[1].uniform_buffer_mask = 8;
    fl.push_constant_size = mid ? 28 : 24;
    for (int s = 0; s < 2; ++s)
        for (int i = 0; i < 10; ++i) vl.sets[s].meta[i].array_size = fl.sets[s].meta[i].array_size = 1;
    return g_dev->request_program(g_dev->request_shader(vert, vn, &vl), g_dev->request_shader(frag, fn, &fl));
}
}  // namespace

void Init(Vulkan::Device* dev) {
    if (g_prog[0][0]) return;
    g_dev = dev;
    InitPictures(dev);
    g_prog[0][0] = Program(kVert, sizeof kVert, kFrag, sizeof kFrag, false, false);
    g_prog[0][1] = Program(kVert, sizeof kVert, kFragLate, sizeof kFragLate, false, true);
}
void MidInit() {
    if (g_prog[1][0]) return;
    g_prog[1][0] = Program(kVertMid, sizeof kVertMid, kFragMid, sizeof kFragMid, true, false);
    g_prog[1][1] = Program(kVertMid, sizeof kVertMid, kFragLateMid, sizeof kFragLateMid, true, true);
}

void Bind(Vulkan::CommandBuffer& cmd, const Sky& s, const float (*vp)[4], const float (*inv)[4], double frame, int scale, bool mid, bool late) {
    cmd.set_program(g_prog[mid][late]);
    Give(cmd, s, vp, inv, frame, float(scale));
}

}  // namespace xsgsky
