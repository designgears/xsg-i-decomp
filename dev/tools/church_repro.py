"""church_repro.py: (fresh game) load No.32, open door u2, go out, open door, come back, push left."""
import sys, subprocess
sys.path.insert(0, '.')
import autoplay, nav
T = '/srv/projects/xsg-i-decomp/.work/tools/'
c = autoplay.Ctl()
subprocess.run(['python3', T + 'load_save.py', '34'], check=True)
subprocess.run(['python3', T + 'go_load.py', '2'], check=True)
def opendoor(x, z):
    nav.face(c, x, z); c(op='press', buttons='CIRCLE', hold=3, gap=30); c(op='idle', n=30)
def through(k):
    st = c(op='state'); here = (st['scene'], st['map'])
    t = nav.triggers(c)[k]
    nav.go_to(c, t['x'], t['z'], y=t['y'], tol=0.4, stop=lambda s: s.get('mode') != 2 or (s['scene'], s['map']) != here)
    return autoplay.run(c, max_frames=3000, idle_stop=40, quiet=True)
nav.go_to(c, 6.46, -9.63)
opendoor(7.187, -8.838); print(through(2))
opendoor(11.722, -7.24); print(through(3))
for i in range(6): print(c(op='step', lx=0, ly=128, n=5)['player'])
c(op='shot', path='/srv/projects/xsg-i-decomp/.work/shots/dock/reenter.png')
