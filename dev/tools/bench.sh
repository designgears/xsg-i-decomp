#!/bin/sh
# bench.sh [INI=prof] [PERF=game|gpu]: save 18 -> ev2110..ev2130 chain (fixed frames, lockstep agent).
# Prints CPU seconds (user+sys) the game and xsg-gpu used during the chain.  PERF: also perf-record that
# process for the chain into .work/agent/bench_<PERF>.data.
cd /srv/projects/xsg-i-decomp/port/tools/agent || exit 1
pkill -f "^python3 agentd.py"; sleep 2
A=/srv/projects/xsg-i-decomp/.work/agent
: > $A/agentd.log
INI=${1:-bench}; PERF=$2
nohup python3 agentd.py $A/$INI.ini > $A/agentd.log 2>&1 &
sleep 1; for i in $(seq 1 60); do grep -q ready $A/agentd.log && break; sleep 1; done
timeout 400 python3 -u /srv/projects/xsg-i-decomp/.work/tools/load_save.py 18 --go > /dev/null
set -- $(/srv/projects/xsg-i-decomp/.work/tools/agent_pids.sh)
G=$1; R=$2
cpu() { cut -d')' -f2- /proc/$1/stat | awk '{print $12+$13}'; }
g0=$(cpu $G); r0=$(cpu $R); w0=$(date +%s)
PP=
tids() { ls /proc/$1/task | tr "\n" "," | sed "s/,$//"; }
if [ -z "$PERF" ]; then
perf stat -x, -e instructions:u,cycles:u -t $(tids $G) -o $A/stat_game.txt 2>/dev/null & SG=$!
perf stat -x, -e instructions:u,cycles:u -t $(tids $R) -o $A/stat_gpu.txt 2>/dev/null & SR=$!
fi
if [ "$PERF" = game ]; then T=$(ps -L -o tid=,pcpu= -p $G | sort -k2 -nr | head -1 | awk '{print $1}'); perf record -q -e cpu-clock:u -F 499 -t $T -o $A/bench_game.data 2>/dev/null & PP=$!; fi
if [ "$PERF" = gpu ]; then T=$(ps -L -o tid=,pcpu= -p $R | sort -k2 -nr | head -1 | awk '{print $1}'); ps -L -o tid=,pcpu=,comm= -p $R | sort -k2 -nr | head -6 > $A/gpu_threads.txt; perf record -q -e cpu-clock:u -F 499 -t $T -o $A/bench_gpu.data 2>$A/perf.err & PP=$!; fi
timeout 900 python3 -u /srv/projects/xsg-i-decomp/.work/tools/jump_ev2110.py $A/shots/bench > $A/jump.log 2>&1
g1=$(cpu $G); r1=$(cpu $R)
[ -n "$PP" ] && kill -INT $PP && wait $PP
[ -n "$SG" ] && kill -INT $SG $SR && wait $SG $SR
for p in $G $R; do kill $p 2>/dev/null; done; pkill -f "^python3 agentd.py"
ins() { grep "$2" $1 | awk -F, '{s+=$1} END {printf "%.1f", s/1e9}'; }
echo "1e9: game instr $(ins $A/stat_game.txt instructions) cycles $(ins $A/stat_game.txt cycles); gpu instr $(ins $A/stat_gpu.txt instructions) cycles $(ins $A/stat_gpu.txt cycles)"
tail -1 $A/jump.log | cut -c1-60
echo "game $(( (g1-g0) )) ticks, gpu $(( (r1-r0) )) ticks (100/s), wall $(( $(date +%s)-w0 )) s"
