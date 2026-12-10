"""JavaNoob's save 26 (Kukai Dock) -> station (cf1830) -> train menu, cursor on Dock; stops there.
Run from port/tools/agent with agentd up on a fresh game."""
import sys
sys.path.insert(0, '.')
import autoplay, nav
c = autoplay.Ctl()
for _ in range(60):
    if c(op='idle', n=30)['frame'] > 700: break
c(op='press', buttons='START', hold=2, gap=120); c(op='press', buttons='DOWN', hold=2, gap=20)
c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=120)
for i in range(30): c(op='press', buttons='DOWN', hold=3, gap=12)
for i in range(4): c(op='press', buttons='UP', hold=3, gap=12)
c(op='idle', n=20); c(op='shot', path='/srv/projects/xsg-i-decomp/.work/shots/dock/load.png')
c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=60)
st = autoplay.run(c, max_frames=3000, idle_stop=40, quiet=True); print('loaded', st, flush=True)
assert st['scene'] == 'cf1760', st
def walk(scene, x, z, y):
    for k in range(6):
        stop = lambda s: s.get('mode') != 2 or bool(autoplay.windows(c)) or s['scene'] != scene
        st, ok = nav.go_to(c, x, z, y=y, tol=0.5, stop=stop)
        if st['scene'] != scene or any(w[3] == 1 for w in autoplay.windows(c)):
            return st
        for _ in range(20):
            if not autoplay.windows(c): break
            c(op='press', buttons='CIRCLE', hold=2, gap=15)
        autoplay.unstick(c)   # mail
        if ok: return st
    return st
t = nav.triggers(c)[1]
walk('cf1760', t['x'], t['z'], t['y'])
st = autoplay.run(c, max_frames=3000, idle_stop=40, quiet=True); print('station', st, flush=True)
walk('cf1830', -11.5, -1.0, 0.0)
for k in range(10):
    if any(w[3] == 1 for w in autoplay.windows(c)): break
    nav.walk_to(c, -13.0, -1.0, tol=0.9, max_steps=40); c(op='step', n=2)
    c(op='press', buttons='CIRCLE', hold=2, gap=20)
    for i in range(8):
        c(op='idle', n=20)
        if autoplay.windows(c): break
    for _ in range(20):
        w = autoplay.windows(c)
        if not w or any(x[3] == 1 for x in w): break
        c(op='press', buttons='CIRCLE', hold=2, gap=15)
    autoplay.unstick(c) if not autoplay.windows(c) else None
c(op='shot', path='/srv/projects/xsg-i-decomp/.work/shots/dock/menu.png')
print('menu', c(op='state'), autoplay.windows(c), flush=True)
