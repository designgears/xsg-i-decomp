#!/bin/sh
# quit the agent's game (if any) and launch it again; returns when the controller is ready
A=/srv/projects/xsg-i-decomp/port/tools/agent
cd $A
timeout 20 python3 -c "
import sys; sys.path.insert(0,'.')
from autoplay import Ctl
try: Ctl()(op='quit')
except Exception as e: pass" 2>/dev/null
for i in $(seq 1 20); do [ -z "$(/srv/projects/xsg-i-decomp/.work/tools/agent_pids.sh)" ] && break; sleep 1; done
# anything left of an earlier agent game (a quit that did not reach it) goes too
for p in $(/srv/projects/xsg-i-decomp/.work/tools/agent_pids.sh); do kill $p 2>/dev/null; done
pkill -f "^python3 agentd.py" 2>/dev/null; sleep 1
: > /srv/projects/xsg-i-decomp/.work/agent/agentd.log
nohup python3 agentd.py /srv/projects/xsg-i-decomp/.work/agent/play.ini > /srv/projects/xsg-i-decomp/.work/agent/agentd.log 2>&1 &
sleep 1
for i in $(seq 1 60); do grep -q ready /srv/projects/xsg-i-decomp/.work/agent/agentd.log && break; sleep 1; done
nohup /srv/projects/xsg-i-decomp/.work/tools/memlog.sh > /srv/projects/xsg-i-decomp/.work/agent/mem.log 2>&1 &
