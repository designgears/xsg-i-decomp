#!/bin/sh
# prof_ev2110.sh OUT.data [INI]: save 18 -> jump ev2110, perf the game's busiest thread for 15 s, starting [DELAY=20] s after the jump
cd /srv/projects/xsg-i-decomp/port/tools/agent || exit 1
pkill -f "^python3 agentd.py"; pkill -f "^python3 -u /srv/projects/xsg-i-decomp/.work/tools/jump"; sleep 2
A=/srv/projects/xsg-i-decomp/.work/agent
: > $A/agentd.log
nohup python3 agentd.py $A/${2:-prof}.ini > $A/agentd.log 2>&1 &
sleep 1; for i in $(seq 1 60); do grep -q ready $A/agentd.log && break; sleep 1; done
timeout 400 python3 -u /srv/projects/xsg-i-decomp/.work/tools/load_save.py 18 --go | tail -1
(timeout 900 python3 -u /srv/projects/xsg-i-decomp/.work/tools/jump_ev2110.py $A/shots/prof > $A/jump.log 2>&1 &)
for i in $(seq 1 300); do grep -q ev2110 $A/jump.log && break; sleep 1; done; sleep ${3:-20}; f=$(grep ev2110 $A/jump.log)
P=$(/srv/projects/xsg-i-decomp/.work/tools/agent_pids.sh | awk '{print $1}')
T=$(ps -L -o tid=,pcpu= -p $P | sort -k2 -nr | head -1 | awk '{print $1}')
echo "frame $f pid $P tid $T"; ps -L -o tid=,pcpu=,comm= -p $P | sort -k2 -nr | head -4
perf record -q -e cpu-clock:u -F 999 -t $T -o "$1" -- sleep 15 2>&1 | tail -1
