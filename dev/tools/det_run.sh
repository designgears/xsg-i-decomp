#!/bin/sh
# one capped game at a time: det_<name>.ini, waits for it to exit
for n in "$@"; do
  for p in $(/srv/projects/xsg-i-decomp/.work/tools/agent_pids.sh); do kill $p; done
  cfg=/srv/projects/xsg-i-decomp/.work/agent/det_$n.ini
  hyprctl dispatch "hl.dsp.exec_cmd(\"[workspace 9 silent] systemd-run --user --scope --quiet -p MemoryMax=4G -p MemorySwapMax=0 -p CPUQuota=400% env $DET_ENV XSG_CONFIG=$cfg /srv/projects/xsg-i-decomp/port/build/xsg > $cfg.log 2>&1\")" >/dev/null
  sleep 3
  while [ -n "$(/srv/projects/xsg-i-decomp/.work/tools/agent_pids.sh)" ]; do sleep 2; done
  echo "$n: $(ls /srv/projects/xsg-i-decomp/.work/shots/det_$n | wc -l) shots"
done
