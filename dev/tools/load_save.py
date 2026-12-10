"""load_save.py N: fresh agent game -> load menu -> save No. N (list order; checks with a screenshot first).
Prints the scene it lands in.  Run from port/tools/agent with agentd up on a fresh game."""
import sys
sys.path.insert(0, '.')
import autoplay
n = int(sys.argv[1]); slots = 26
c = autoplay.Ctl()
for _ in range(60):
    if c(op='idle', n=30)['frame'] > 700: break
c(op='press', buttons='START', hold=2, gap=120); c(op='press', buttons='DOWN', hold=2, gap=20)
c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=120)
for i in range(n - 1): c(op='press', buttons='DOWN', hold=4, gap=45)

c(op='idle', n=20); c(op='shot', path='/srv/projects/xsg-i-decomp/.work/shots/dock/load_%d.png' % n)
if '--go' in sys.argv:
    c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=60)
    st = autoplay.run(c, max_frames=3000, idle_stop=40, quiet=True)
    print('loaded', st)
