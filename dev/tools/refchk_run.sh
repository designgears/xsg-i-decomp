#!/bin/sh
# refchk_run.sh SHOTDIR: fresh agent game with .work/agent/refchk.ini (vu1_ref_check), save 18, ev2110 -> ev2130 chain.
cd /srv/projects/xsg-i-decomp/port/tools/agent || exit 1
pkill -f "^python3 agentd.py"; pkill -f "^python3 -u /srv/projects/xsg-i-decomp/.work/tools/jump"; sleep 2
A=/srv/projects/xsg-i-decomp/.work/agent
: > $A/agentd.log
nohup python3 agentd.py $A/${2:-refchk}.ini > $A/agentd.log 2>&1 &
sleep 1; for i in $(seq 1 60); do grep -q ready $A/agentd.log && break; sleep 1; done
timeout 400 python3 -u /srv/projects/xsg-i-decomp/.work/tools/load_save.py 18 --go | tail -1
timeout 900 python3 -u /srv/projects/xsg-i-decomp/.work/tools/jump_ev2110.py "$1" > $A/jump.log 2>&1
tail -3 $A/jump.log
grep "\[vu1ref\]" $A/${2:-refchk}.ini.log | grep -v checked
grep "\[vu1ref\] checked" $A/${2:-refchk}.ini.log | tail -1
