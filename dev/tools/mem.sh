#!/bin/sh
# memory of the agent game's scope, MB
P=$(/srv/projects/xsg-i-decomp/.work/tools/agent_pids.sh | awk "{print \$2}" | head -1); [ -z "$P" ] && { echo gone; exit; }
cg=$(cut -d: -f3 /proc/$P/cgroup); echo "$(( $(cat /sys/fs/cgroup$cg/memory.current) >> 20 ))MB anon=$(awk '/RssAnon/{print int($2/1024)}' /proc/$P/status)MB avail=$(awk '/MemAvailable/{print int($2/1048576)}' /proc/meminfo)G"
