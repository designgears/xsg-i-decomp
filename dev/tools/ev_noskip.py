"""JavaNoob's save 23 (Elsa, U.M.N. port, cf0520) -> cf0510 bridge -> the Captain -> "Yes, please depart"
-> events -> stops when ev2490 (leaving the dock) begins.  Run from port/tools/agent, agentd up, fresh game."""
import sys
sys.path.insert(0, '.')
import autoplay, route, nav
route.c = autoplay.Ctl(); c = route.c
for _ in range(60):
    if c(op='idle', n=30)['frame'] > 700: break
c(op='press', buttons='START', hold=2, gap=120); c(op='press', buttons='DOWN', hold=2, gap=20)
c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=120)
for i in range(22): c(op='press', buttons='DOWN', hold=4, gap=45)
c(op='idle', n=15); c(op='shot', path='/srv/projects/xsg-i-decomp/.work/shots/dock/noskip_load.png')
if len(sys.argv) > 1 and sys.argv[1] == '--menu': sys.exit(0)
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
while True:   # skip the cutscenes before it in short holds, so the skip never runs into ev2490
    st = c(op='state')
    if st['scene'] == 'ev2490': break
    if False:
        pass
    elif any(x[2] in (8, 0x11) or x[3] == 1 for x in autoplay.windows(c)):   # text, or a menu (the default)
        c(op='press', buttons='CIRCLE', hold=1, gap=2)
    else:
        c(op='idle', n=4)
print('ev2490', st, flush=True)
