#pragma once
/* Blending, the depth test and the write masks of the parts and the prims, set in the command buffer
 * (VK_EXT_extended_dynamic_state3, as native.cpp's FixedState) where the card can: as part of a pipeline, each mix of
 * them the game uses was a pipeline of its own, made on the draw thread when first met, 40 to 230 ms each on a first start. */
#include "command_buffer.hpp"
#include "device.hpp"

namespace eg {

struct Fixed {
    bool blend = false, zwrite = true;
    VkBlendFactor sf = VK_BLEND_FACTOR_ONE, df = VK_BLEND_FACTOR_ZERO, sa = VK_BLEND_FACTOR_ONE, da = VK_BLEND_FACTOR_ZERO;
    VkBlendOp op = VK_BLEND_OP_ADD, opa = VK_BLEND_OP_ADD;
    VkCompareOp zcmp = VK_COMPARE_OP_ALWAYS;
    uint32_t mask = 15;
};

/* One colour attachment (Stage::Use's render pass).  Begin after the pipeline state was reset, Set before each draw. */
class FixedState {
public:
    static bool Can(Vulkan::Device& dev) {
        const auto& e = dev.get_device_features().xsg_dynamic3_features;
        return e.extendedDynamicState3ColorBlendEnable && e.extendedDynamicState3ColorBlendEquation && e.extendedDynamicState3ColorWriteMask;
    }
    void Begin(Vulkan::CommandBuffer& cmd) {
        if (!on_) return;
        cmd.set_xsg_dynamic(true);
        first_ = true;      // (a pipeline of fixed state may have been bound since)
    }
    void Set(Vulkan::CommandBuffer& cmd, const Fixed& f) {
        if (!on_) {
            cmd.set_blend_enable(f.blend);
            if (f.blend) cmd.set_blend_factors(f.sf, f.sa, f.df, f.da), cmd.set_blend_op(f.op, f.opa);
            cmd.set_depth_test(true, f.zwrite);
            cmd.set_depth_compare(f.zcmp);
            cmd.set_color_write_mask(f.mask);
            return;
        }
        const auto& vk = cmd.get_device().get_device_table();
        const VkCommandBuffer cb = cmd.get_command_buffer();
        if (first_) vk.vkCmdSetDepthTestEnable(cb, VK_TRUE);
        if (first_ || f.zwrite != now_.zwrite) vk.vkCmdSetDepthWriteEnable(cb, f.zwrite);
        if (first_ || f.zcmp != now_.zcmp) vk.vkCmdSetDepthCompareOp(cb, f.zcmp);
        if (first_ || f.blend != now_.blend) {
            const VkBool32 on = f.blend;
            vk.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &on);
        }
        if (first_ || (f.blend && (f.sf != now_.sf || f.df != now_.df || f.sa != now_.sa || f.da != now_.da || f.op != now_.op || f.opa != now_.opa))) {
            const VkColorBlendEquationEXT e = {f.sf, f.df, f.op, f.sa, f.da, f.opa};
            vk.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &e);
        }
        if (first_ || f.mask != now_.mask) {
            const VkColorComponentFlags m = f.mask & 15;
            vk.vkCmdSetColorWriteMaskEXT(cb, 0, 1, &m);
        }
        const Fixed was = now_;
        now_ = f;
        if (!f.blend && !first_) now_.sf = was.sf, now_.df = was.df, now_.sa = was.sa, now_.da = was.da, now_.op = was.op, now_.opa = was.opa;   // (the equation set last)
        first_ = false;
    }
    void Enable(bool on) { on_ = on; }

private:
    bool on_ = false, first_ = true;
    Fixed now_;
};

}  // namespace eg
