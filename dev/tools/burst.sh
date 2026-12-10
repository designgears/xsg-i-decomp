#!/bin/bash
# burst.sh CFG OUTDIR DELAY N STEP: launch on ws9, wait DELAY s, grab N shots STEP s apart, kill
# (the window is matched by its process's XSG_CONFIG, so other runs on ws9 are left alone)
cfg=$(realpath "$1"); out=$2; mkdir -p $out; : > $cfg.log
hyprctl dispatch "hl.dsp.exec_cmd(\"[workspace 9 silent] env XSG_CONFIG=$cfg /srv/projects/xsg-i-decomp/port/build/xsg > $cfg.log 2>&1\")" >/dev/null
timeout $3 tail -f /dev/null
id=$(hyprctl clients -j | python3 -c "
import json,sys,os
cfg=sys.argv[1]
for c in json.load(sys.stdin):
  try: env=open('/proc/%d/environ'%c['pid'],'rb').read()
  except OSError: continue
  if c['workspace']['name']=='9' and ('XSG_CONFIG='+cfg).encode()+b'\0' in env: print(c['stableId'])" "$cfg" | head -1)
for i in $(seq 1 $4); do [ -n "$id" ] && grim -T $id "$out/$(printf %03d $i).png"; timeout $5 tail -f /dev/null; done
for p in $(pgrep -f 'port/build/xsg$'); do grep -qa "XSG_CONFIG=$cfg" /proc/$p/environ 2>/dev/null && kill $p; done
timeout 3 tail -f /dev/null
for p in $(pgrep xsg-gpu); do grep -qa "XSG_CONFIG=$cfg" /proc/$p/environ 2>/dev/null && kill $p; done
