#!/bin/sh
# dock_menu.sh [CFG]: JavaNoob's save 26 (Kukai Dock, cf1760) -> walk to the train (trigger 1) -> stop at the destination menu
CFG=${1:-/srv/projects/xsg-i-decomp/.work/agent/dock.ini}
A=/srv/projects/xsg-i-decomp/port/tools/agent
cd $A
pkill -f "^python3 agentd.py" ; sleep 1
: > /srv/projects/xsg-i-decomp/.work/agent/agentd.log
nohup python3 agentd.py "$CFG" > /srv/projects/xsg-i-decomp/.work/agent/agentd.log 2>&1 &
sleep 1; for i in $(seq 1 60); do grep -q ready /srv/projects/xsg-i-decomp/.work/agent/agentd.log && break; sleep 1; done
timeout 500 python3 -u -c "
import sys; sys.path.insert(0,'.')
import autoplay, nav
c=autoplay.Ctl()
for _ in range(60):
  if c(op='idle',n=30)['frame']>700: break
c(op='press',buttons='START',hold=2,gap=120); c(op='press',buttons='DOWN',hold=2,gap=20)
c(op='press',buttons='CIRCLE',hold=2,gap=120); c(op='press',buttons='CIRCLE',hold=2,gap=120)
for i in range(25): c(op='press',buttons='DOWN',hold=2,gap=6)
c(op='press',buttons='CIRCLE',hold=2,gap=120); c(op='press',buttons='CIRCLE',hold=2,gap=120); c(op='press',buttons='CIRCLE',hold=2,gap=60)
st=autoplay.run(c,max_frames=3000,idle_stop=40,quiet=True); print('loaded',st)
t=nav.triggers(c)[1]
nav.go_to(c,t['x'],t['z'],y=t['y'],tol=0.4,stop=lambda s:s.get('mode')!=2 or bool(autoplay.windows(c)))
for i in range(60):
  w=autoplay.windows(c)
  if any(x[3]==1 for x in w): break
  if w: c(op='press',buttons='CIRCLE',hold=2,gap=10)
  else: c(op='idle',n=10)
print('menu', c(op='state'), autoplay.windows(c)); c(op='shot',path='/srv/projects/xsg-i-decomp/.work/shots/dock/menu.png')
"
