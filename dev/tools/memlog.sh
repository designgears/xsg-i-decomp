#!/bin/sh
while pgrep -x xsg-gpu >/dev/null; do echo "$(date +%T) $(/srv/projects/xsg-i-decomp/.work/tools/mem.sh)"; sleep 1; done
