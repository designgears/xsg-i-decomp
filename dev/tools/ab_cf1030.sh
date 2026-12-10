#!/bin/sh
# ab_cf1030.sh CFG: Jr. save -> cf1030, 1900 frames idle; prints the last [prof] stage lines
A=/srv/projects/xsg-i-decomp/port/tools/agent
cd $A
: > /srv/projects/xsg-i-decomp/.work/agent/agentd.log
nohup python3 agentd.py "$1" > /srv/projects/xsg-i-decomp/.work/agent/agentd.log 2>&1 &
sleep 1; for i in $(seq 1 60); do grep -q ready /srv/projects/xsg-i-decomp/.work/agent/agentd.log && break; sleep 1; done
timeout 500 python3 -u -c "
import sys; sys.path.insert(0,'.')
import autoplay, route
route.c=autoplay.Ctl(); c=route.c
for _ in range(60):
  if c(op='idle',n=30)['frame']>700: break
c(op='press',buttons='START',hold=2,gap=120); c(op='press',buttons='DOWN',hold=2,gap=20)
c(op='press',buttons='CIRCLE',hold=2,gap=120); c(op='press',buttons='CIRCLE',hold=2,gap=120)
for i in range(21): c(op='press',buttons='DOWN',hold=2,gap=6)
c(op='press',buttons='UP',hold=2,gap=10); c(op='press',buttons='UP',hold=2,gap=10)
c(op='press',buttons='CIRCLE',hold=2,gap=120); c(op='press',buttons='CIRCLE',hold=2,gap=120); c(op='press',buttons='CIRCLE',hold=2,gap=60)
autoplay.run(c,max_frames=3000,idle_stop=40,quiet=True)
route.goto_trigger(1); route.goto_trigger(7)
c(op='idle',n=1900)
c(op='quit')" 2>&1 | tail -3
grep -E "streamed buffers" "$1.log" | head -1
grep -E "^\[prof\] vsync [0-9]+: wall" "$1.log" | tail -3 | grep -oE "wall [0-9.]+|batch [0-9.]+|live-decode [0-9.]+|live-record [0-9.]+|live-submit [0-9.]+|Sx [0-9.]+|post [0-9.]+" | paste - - - - - - -
