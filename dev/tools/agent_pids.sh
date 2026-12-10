#!/bin/sh
# pids of the agent's game (xsg started with XSG_CONFIG=.../.work/agent/play.ini) and its xsg-gpu
for p in $(pgrep -x xsg); do
  grep -qa "XSG_CONFIG=/srv/projects/xsg-i-decomp/.work/agent/" /proc/$p/environ 2>/dev/null || continue
  echo "$p $(pgrep -P $p -x xsg-gpu)"
done
