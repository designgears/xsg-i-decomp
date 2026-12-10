#!/bin/sh
# jr_run.sh CFG: JavaNoob's Jr. save (file 20) -> cf1050 -> cf1030 bridge terminal -> boss -> ev2380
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
timeout 1700 python3 -u -c "
import sys; sys.path.insert(0,'.')
import autoplay, route, nav
route.c=autoplay.Ctl(); c=route.c
for _ in range(60):
  if c(op='idle',n=30)['frame']>700: break
c(op='press',buttons='START',hold=2,gap=120); c(op='press',buttons='DOWN',hold=2,gap=20)
c(op='press',buttons='CIRCLE',hold=2,gap=120); c(op='press',buttons='CIRCLE',hold=2,gap=120)
for i in range(21): c(op='press',buttons='DOWN',hold=2,gap=6)
c(op='press',buttons='UP',hold=2,gap=10); c(op='press',buttons='UP',hold=2,gap=10)
c(op='press',buttons='CIRCLE',hold=2,gap=120); c(op='press',buttons='CIRCLE',hold=2,gap=120); c(op='press',buttons='CIRCLE',hold=2,gap=60)
st=autoplay.run(c,max_frames=3000,idle_stop=40,quiet=True); print('loaded',st)
autoplay.skip_events(c,True)
route.goto_trigger(1); route.goto_trigger(7)
nav.go_to(c,0.0,-1.2,y=0.0,tol=0.5,stop=lambda s:s.get('mode')!=2 or bool(autoplay.windows(c)))
autoplay.run(c,max_frames=6000,idle_stop=200,quiet=True)
autoplay.skip_events(c,False)
for k in range(40):
  r=nav.scan_use(c,0.0,-1.5,radius=2.0,step=0.6,y=0.0)
  if r: break
print('terminal',r)
for k in range(60):
  st=autoplay.run(c,max_frames=4000,idle_stop=1500,quiet=True)
  if st['scene']=='ev2380': break
print('at',c(op='state'))
"
