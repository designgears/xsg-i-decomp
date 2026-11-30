"""Send commands to agentd.py.  Each argument is one command:

    agentctl.py state
    agentctl.py press:CIRCLE press:CIRCLE*5 idle:60 shot:/tmp/a.png
    agentctl.py walk:LX,LY,N            (left stick for N pad reads)
    agentctl.py hold:CROSS,N
    agentctl.py peek:GameLoopState+0xc,4
    agentctl.py '{"op": "state"}'       (raw JSON)
"""
import json
import socket
import sys


def parse(a):
    if a.startswith("{"):
        return json.loads(a)
    op, _, arg = a.partition(":")
    if op == "press":
        b, _, times = arg.partition("*")
        return {"op": "press", "buttons": b, "times": int(times or 1)}
    if op == "idle":
        return {"op": "idle", "n": int(arg or 1)}
    if op == "shot":
        return {"op": "shot", "path": arg or "/tmp/xsg-shot.png"}
    if op == "walk":
        lx, ly, n = (int(v) for v in arg.split(","))
        return {"op": "step", "lx": lx, "ly": ly, "n": n}
    if op == "hold":
        b, n = arg.split(",")
        return {"op": "step", "buttons": b, "n": int(n)}
    if op == "peek":
        where, n = arg.split(",")
        name, _, off = where.partition("+")
        addr = int(name, 0) if name[:1].isdigit() else name
        return {"op": "peek", "addr": addr, "off": int(off or "0", 0), "n": int(n, 0)}
    return {"op": op}


def main():
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect("/srv/projects/xsg-i-decomp/.work/agent/ctl.sock")
    f = s.makefile("rwb", buffering=0)
    for a in sys.argv[1:]:
        f.write((json.dumps(parse(a)) + "\n").encode())
        print(f.readline().decode().rstrip())


if __name__ == "__main__":
    main()
