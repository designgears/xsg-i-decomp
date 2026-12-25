#pragma once
/* Pipelines made before they are needed (port/docs/ENGINE.md, "Pipelines ahead").  A pipeline that a draw meets first is
 * made on the draw thread, 40 to 230 ms each on a first start (no pipeline cache, none of the driver's): a stutter.  The
 * ones play meets are in a list that ships with the program (eg_warm_list.inc, states only), made from runs with
 * [debug] pipelines_seen by port/tools/pipelines_list.py; at the start a thread makes them while the logos and the title are shown. */
#include "device.hpp"

namespace eg::warm {

/* A program by a name that stays when its shaders change: the list refers to it so.  "eg." programs are the new engine's. */
void Name(const Vulkan::Program* p, const char* name);
/* After every renderer's programs were made (and named): writes down, or makes ahead, as [debug] pipelines_seen says. */
void Start(Vulkan::Device& dev, bool engine);

}  // namespace eg::warm
