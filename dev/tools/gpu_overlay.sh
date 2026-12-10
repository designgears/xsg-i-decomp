#!/bin/sh
# xsg-gpu with the Steam overlay + fossilize implicit layers switched on (as a Steam launch would)
export ENABLE_VK_LAYER_VALVE_steam_overlay_1=1 ENABLE_VK_LAYER_VALVE_steam_fossilize_1=1 VK_LOADER_DEBUG=layer
exec /srv/projects/xsg-i-decomp/port/build/gpu/xsg-gpu "$@"
