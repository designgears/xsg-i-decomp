"""door_rt.py K: walk through trigger K, then turn around and walk back in; report positions."""
import sys, math
sys.path.insert(0, '.')
import autoplay, nav, mapview
c = autoplay.Ctl()
k = int(sys.argv[1])
st = c(op='state'); here = (st['scene'], st['map'])
t = nav.triggers(c)[k]
st, ok = nav.go_to(c, t['x'], t['z'], y=t['y'], tol=0.4, stop=lambda s: s.get('mode') != 2 or (s['scene'], s['map']) != here)
print('go_to', ok, st)
st = autoplay.run(c, max_frames=3000, idle_stop=40, quiet=True)
print('after', st)
c(op='shot', path='/srv/projects/xsg-i-decomp/.work/shots/dock/door_out.png')
mapview.render(c, '/srv/projects/xsg-i-decomp/.work/shots/dock/door_out_map.png')
for kk, v in nav.triggers(c).items(): print(kk, v)
