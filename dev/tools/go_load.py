"""go_load.py UPS: from the load list, press UP n times, load, run until idle."""
import sys
sys.path.insert(0, '.')
import autoplay
c = autoplay.Ctl()
for i in range(int(sys.argv[1])): c(op='press', buttons='UP', hold=4, gap=45)
c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=120); c(op='press', buttons='CIRCLE', hold=2, gap=60)
st = autoplay.run(c, max_frames=3000, idle_stop=40, quiet=True)
print('loaded', st)
print(c(op='state'))
c(op='shot', path='/srv/projects/xsg-i-decomp/.work/shots/dock/after_load.png')
