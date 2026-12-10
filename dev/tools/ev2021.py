"""JavaNoob's save 12 (Pleroma Dock, cf0810) -> along the planner's waypoints to trigger 1 -> ev2021,
which plays (text answered, nothing skipped) with a window shot every 150 frames in MC_PRO08.
Run from port/tools/agent, agentd up on a fresh game; SHOTS dir as argv[1]."""
import os, sys
sys.path.insert(0, '.')
import autoplay, nav
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
c = autoplay.Ctl()
for _ in range(60):
    if c(op='idle', n=30)['frame'] > 700: break
c(op='press', buttons='START', hold=2, gap=120); c(op='press', buttons='DOWN', hold=2, gap=20)
c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=120)
for i in range(11): c(op='press', buttons='DOWN', hold=4, gap=45)
c(op='idle', n=15); c(op='shot', path=out + '/load.png')
c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=60)
st = autoplay.run(c, max_frames=3000, idle_stop=40, quiet=True); print('loaded', st, flush=True)
assert st['scene'] == 'cf0810', st
t = nav.triggers(c)[1]
nav.follow(c, t['x'], t['z'], y=t['y'], tol=0.25)
for i in range(40):
    st = c(op='state')
    if st['scene'] != 'cf0810': break
    c(op='idle', n=10)
assert st['scene'] == 'ev2021', st
last = st['map']; nxt = 0
while st['scene'] == 'ev2021':
    if any(x[2] in (8, 0x11) for x in autoplay.windows(c)): st = c(op='press', buttons='CIRCLE', hold=1, gap=2)
    else: st = c(op='idle', n=15)
    if st['map'] != last: print(st['frame'], st['map'], flush=True); last = st['map']
    if st['map'] == 'MC_PRO08' and st['frame'] >= nxt:
        c(op='shot', path='%s/%06d.png' % (out, st['frame'])); nxt = st['frame'] + 150
print('end', st, flush=True)
