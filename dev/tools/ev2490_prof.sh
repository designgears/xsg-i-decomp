#!/bin/sh
# ev2490_prof.sh OUT.data: route to ev2490, then perf of xsg-gpu's main thread while the cutscene plays (autoplay)
A=/srv/projects/xsg-i-decomp/port/tools/agent
cd $A
pkill -f "^python3 agentd.py"; sleep 1
: > /srv/projects/xsg-i-decomp/.work/agent/agentd.log
nohup python3 agentd.py /srv/projects/xsg-i-decomp/.work/agent/ev2490.ini > /srv/projects/xsg-i-decomp/.work/agent/agentd.log 2>&1 &
sleep 1; for i in $(seq 1 60); do grep -q ready /srv/projects/xsg-i-decomp/.work/agent/agentd.log && break; sleep 1; done
timeout 1500 python3 -u /srv/projects/xsg-i-decomp/.work/tools/ev2490.py || exit 1
G=$(/srv/projects/xsg-i-decomp/.work/tools/agent_pids.sh | awk '{print $2}')
(timeout 900 python3 -c "
import sys; sys.path.insert(0,'.')
import autoplay
c=autoplay.Ctl()
st=c(op='state')
while st['scene']=='ev2490':   # let it play: only text windows get a key
  if any(x[2] in (8, 0x11) for x in autoplay.windows(c)): st=c(op='press',buttons='CIRCLE',hold=1,gap=2)
  else: st=c(op='idle',n=30)
print('done', st)" > /srv/projects/xsg-i-decomp/.work/shots/ev2490_drive.out 2>&1 &)
perf record -q -e cpu-clock:u -c 1000000 --user-callchains --call-graph dwarf,8192 -m 16 -t $G -o "$1" -- sleep 60 2>&1 | tail -1
