#!/bin/sh
# prof_cf1030.sh CFG OUT: Jr. save -> cf1030, then a 20 s perf record of xsg-gpu while frames run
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
c(op='idle',n=300)" >/dev/null 2>&1
G=$(/srv/projects/xsg-i-decomp/.work/tools/agent_pids.sh | awk '{print $2}')
(timeout 60 python3 -c "
import sys; sys.path.insert(0,'.')
from autoplay import Ctl
c=Ctl(); c(op='idle',n=1500); c(op='quit')" >/dev/null 2>&1 &)
perf record -q -e cpu-clock:u -c 1000000 --user-callchains --call-graph dwarf,8192 -m 16 -t $G -o "$2" -- sleep 20 2>&1 | tail -1
