import sys
sys.path.insert(0, '.')
import autoplay, route, nav
route.c = autoplay.Ctl(); c = route.c
STOP = int(sys.argv[1]) if len(sys.argv) > 1 else 10**9
c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=60)
st = autoplay.run(c, max_frames=3000, idle_stop=40, quiet=True); print('loaded', st, flush=True)
assert st['scene'] == 'cf0520', st
route.goto_trigger(1, scene_after='cf0510')
nav.interact(c, 0.007, -3.65, y=-1.1)          # Tony: walks down into the pit
for _ in range(30):
    if not autoplay.windows(c): break
    c(op='press', buttons='CIRCLE', hold=2, gap=10)
autoplay.unstick(c)
c(op='step', lx=128, ly=255, n=45)               # up the ramp to the deck
nav.walk_to(c, -1.3, 1.66, tol=0.4, max_steps=100)
nav.face(c, -2.02, 1.66); c(op='press', buttons='CIRCLE', hold=2, gap=20)
for i in range(150):
    w = autoplay.windows(c)
    if any(x[3] == 1 for x in w): break
    if w: c(op='press', buttons='CIRCLE', hold=2, gap=10)
    else: c(op='idle', n=10)
assert any(x[3] == 1 for x in autoplay.windows(c)), 'no departure prompt'
c(op='idle', n=15)   # Yes, please depart (the default): answered in the loop below
import os
OUT = sys.argv[2] if len(sys.argv) > 2 else '/srv/projects/xsg-i-decomp/.work/agent/shots/els07'
os.makedirs(OUT, exist_ok=True)
nxt = 0; seen = False
while True:
    st = c(op='state')
    if st['map'] == 'MC_GNU01' and st['scene'] in ('ev2470', 'ev2480'):
        seen = True
        if st['frame'] >= nxt:
            c(op='shot', path='%s/w%06d.png' % (OUT, st['frame'])); nxt = st['frame'] + 300
    elif seen or st['frame'] >= STOP:
        break
    if any(x[2] in (8, 0x11) or x[3] == 1 for x in autoplay.windows(c)):
        c(op='press', buttons='CIRCLE', hold=1, gap=2)
    else:
        c(op='idle', n=4)
print('els07 done', st, flush=True)
