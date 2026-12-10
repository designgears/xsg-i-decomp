import sys, math
sys.path.insert(0, '.')
from autoplay import Ctl; import nav
c = Ctl()
bx, bz = 8.2, 12.6
# approach from each side; ladder base, press circle facing it, push up
for ax, az in ((8.2, 13.3), (8.2, 11.9), (8.9, 12.6), (7.5, 12.6)):
    st, ok = nav.go_to(c, ax, az, y=0, tol=0.25)
    nav.face(c, bx, bz)
    c(op='press', buttons='CIRCLE', hold=2, gap=40)
    st = c(op='state'); ys = []
    for _ in range(60):
        st = c(op='step', ly=0, n=10); ys.append(round(st['player'][1], 2))
    print('from', (ax, az), 'ok', ok, 'heights', ys[:3], '... max', max(ys), 'end', st['player'], flush=True)
    c(op='shot', path='/srv/projects/xsg-i-decomp/.work/shots/dock/climb.png')
    if max(ys) > 0.5:
        break
