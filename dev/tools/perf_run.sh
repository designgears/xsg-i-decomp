#!/bin/sh
# perf_run.sh CFG OUT: launch the agent's game with CFG, load the save, walk Shion's room -> D1 lounge, copy the log to OUT
A=/srv/projects/xsg-i-decomp/port/tools/agent
cd $A
timeout 20 python3 -c "
import sys; sys.path.insert(0,'.')
from autoplay import Ctl
try: Ctl()(op='quit')
except Exception: pass" 2>/dev/null
sleep 3
: > /srv/projects/xsg-i-decomp/.work/agent/agentd.log
nohup python3 agentd.py "$1" > /srv/projects/xsg-i-decomp/.work/agent/agentd.log 2>&1 &
sleep 1; for i in $(seq 1 60); do grep -q ready /srv/projects/xsg-i-decomp/.work/agent/agentd.log && break; sleep 1; done
timeout 900 python3 -u -c "
import sys,time; sys.path.insert(0,'.')
import autoplay, route, nav
route.c=autoplay.Ctl(); c=route.c
route.load_game(); autoplay.skip_events(c,False)
c(op='idle',n=600)
nav.go_to(c,13.2*0+(-2.0),-1.5,y=0.0,tol=0.5)
route.goto_trigger(1)
for wx,wz in ((10.6,-28.0),(12.2,-20.0),(10.6,-28.0)):
  nav.walk_to(c,wx,wz,tol=0.5,max_steps=150)
c(op='idle',n=900)
print('done',c(op='state'))
" 2>&1 | tail -2
cp "$1.log" "$2"
