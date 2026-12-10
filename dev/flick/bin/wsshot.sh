#!/bin/bash
# wsshot.sh CONFIG.ini SECONDS_AFTER_SCENE OUT.png [SCENE]: run on workspace 9, wait for the scene, wait, capture, stop.
cfg=$(realpath "$1"); wait_s=$2; out=$3; scene=${4:-cf}
log=$cfg.log
: > "$log"
hyprctl dispatch "hl.dsp.exec_cmd(\"[workspace 9 silent] env XSG_CONFIG=$cfg /srv/projects/xsg-i-decomp/port/build/xsg > $log 2>&1\")" >/dev/null
for i in $(seq 1 90); do grep -aq "room\] vblank [0-9]* scene $scene" $log 2>/dev/null && break; timeout 2 tail -f /dev/null; done
timeout $wait_s tail -f /dev/null
id=$(hyprctl clients -j | python3 -c "
import json,sys
for c in json.load(sys.stdin):
  if c['workspace']['name']=='9' and c['class']=='xsg-gpu': print(c['stableId'])" | head -1)
[ -n "$id" ] && grim -T $id "$out"
n=0; for extra in ${SHOTS:-}; do n=$((n+1)); timeout $extra tail -f /dev/null; grim -T $id "${out%.png}_$n.png"; done
for p in $(pgrep -f 'port/build/xsg$'); do grep -qa "XSG_CONFIG=$cfg" /proc/$p/environ 2>/dev/null && kill $p; done
timeout 3 tail -f /dev/null
for p in $(pgrep xsg-gpu); do grep -qa "XSG_CONFIG=$cfg" /proc/$p/environ 2>/dev/null && kill $p; done
