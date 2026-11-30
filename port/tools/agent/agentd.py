"""Hold one game connection across many commands (agentctl.py talks to this).

    python3 agentd.py CFG [CTL_SOCKET]      # launches the game (CFG names [debug] agent)

Commands (one JSON object per line on CTL_SOCKET, default /srv/projects/xsg-i-decomp/.work/agent/ctl.sock), each answered
with one JSON line:
    {"op": "state"}                                  frame, scene, map, mode, player
    {"op": "step", "buttons": "CIRCLE", "n": 2, "lx":128, "ly":128, "rx":128, "ry":128}
    {"op": "press", "buttons": "CIRCLE", "hold": 2, "gap": 4, "times": 1}
    {"op": "idle", "n": 30}
    {"op": "shot", "path": "/tmp/x.png"}
    {"op": "peek", "addr": "GameLoopState" | 1234, "off": 0, "n": 16}
    {"op": "poke", "addr": ..., "off": 0, "hex": "..."}
    {"op": "sym", "name": "..."}
    {"op": "quit"}
"""
import json
import os
import socket
import sys

sys.path.insert(0, os.path.dirname(__file__))
from xsgagent import Game  # noqa: E402


def state(g):
    d = {"frame": g.frame, "scene": g.scene, "map": g.map}
    try:
        d["mode"] = g.mode()
        d["player"] = g.player_pos()
    except Exception as e:  # noqa: BLE001
        d["err"] = str(e)
    return d


def handle(g, c):
    op = c.get("op")
    if op == "state":
        return state(g)
    if op == "step":
        g.step(c.get("buttons", 0), c.get("lx", 128), c.get("ly", 128), c.get("rx", 128), c.get("ry", 128), c.get("n", 1))
        return state(g)
    if op == "press":
        for _ in range(c.get("times", 1)):
            g.press(c["buttons"], c.get("hold", 2), c.get("gap", 4))
        return state(g)
    if op == "idle":
        g.idle(c.get("n", 1))
        return state(g)
    if op == "shot":
        return {"path": g.shot(c.get("path", "/tmp/xsg-shot.png"))}
    if op == "peek":
        return {"hex": g.peek(g.addr(c["addr"]) + c.get("off", 0), c.get("n", 4)).hex()}
    if op == "poke":
        g.poke(g.addr(c["addr"]) + c.get("off", 0), bytes.fromhex(c["hex"]))
        return {"ok": True}
    if op == "sym":
        return {"addr": g.sym.addr.get(c["name"])}
    return {"err": "unknown op"}


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    cfg = args[0]
    ctl = args[1] if len(args) > 1 else "/srv/projects/xsg-i-decomp/.work/agent/ctl.sock"
    # --attach: connect to a game that is already running (it accepts a new controller any time)
    g = Game(Game.cfg_value(os.path.abspath(cfg), "agent")) if "--attach" in sys.argv else Game.launch(cfg)
    if os.path.exists(ctl):
        os.unlink(ctl)
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(ctl)
    srv.listen(4)
    print("agentd ready", state(g), flush=True)
    while True:
        conn, _ = srv.accept()
        f = conn.makefile("rwb", buffering=0)
        try:
            lines = list(_serve(g, f))
        except (BrokenPipeError, ConnectionResetError):
            pass   # the client went away mid-reply: keep the game connection
        conn.close()


def _serve(g, f):
    if True:
        for line in f:
            try:
                c = json.loads(line)
                if c.get("op") == "quit":
                    f.write(b'{"ok": true}\n')
                    g.kill()
                    os._exit(0)
                r = handle(g, c)
            except EOFError:
                f.write(b'{"err": "game gone"}\n')
                os._exit(1)
            except Exception as e:  # noqa: BLE001
                r = {"err": repr(e)}
            f.write((json.dumps(r) + "\n").encode())
        yield None


if __name__ == "__main__":
    main()
