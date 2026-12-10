#!/bin/bash
# run.sh CONFIG.ini OUTPREFIX "n1 n2 ..." : run on ws9, grim after the Nth "test: " log line (plus 0.4 s), stop.
cfg=$(realpath "$1"); out=$2; marks=$3
log=$cfg.log; : > "$log"
hyprctl dispatch "hl.dsp.exec_cmd(\"[workspace 9 silent] env XSG_MOUSE_LOG=1 ${XENV:-} XSG_CONFIG=$cfg /srv/projects/xsg-i-decomp/port/build/xsg > $log 2>&1\")" >/dev/null
id=""
for n in $marks; do
  for i in $(seq 1 600); do [ "$(grep -ac 'test: ' $log)" -ge $n ] && break; timeout 0.2 tail -f /dev/null; done
  timeout 0.5 tail -f /dev/null
  if [ -z "$id" ]; then gp=""; for p in $(pgrep xsg-gpu); do grep -qa "XSG_CONFIG=$cfg" /proc/$p/environ 2>/dev/null && gp=$p; done
    id=$(hyprctl clients -j | python3 -c "
import json,sys
for c in json.load(sys.stdin):
  if str(c['pid'])=='$gp': print(c['stableId'])" | head -1); fi
  [ -n "$id" ] && grim -T $id "${out}_$n.png" && echo "shot ${out}_$n.png"
done
for p in $(pgrep -f 'port/build/xsg$'); do grep -qa "XSG_CONFIG=$cfg" /proc/$p/environ 2>/dev/null && kill $p; done
timeout 3 tail -f /dev/null
for p in $(pgrep xsg-gpu); do grep -qa "XSG_CONFIG=$cfg" /proc/$p/environ 2>/dev/null && kill $p; done
