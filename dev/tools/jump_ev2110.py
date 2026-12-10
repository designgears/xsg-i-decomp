"""jump_ev2110.py SHOTDIR: from a loaded field save, jump to ev2110 (args_jump + jthreadResetFunc) and play
ev2110 -> ev2120 -> ev2121 -> ev2130 (text answered, nothing skipped), a shot every 300 frames."""
import os, sys, struct
sys.path.insert(0, '.')
import autoplay
D = sys.argv[1]; os.makedirs(D, exist_ok=True)
c = autoplay.Ctl()
fn = c(op='sym', name='scriptReset_jump')['addr']
c(op='poke', addr='args_jump', hex=struct.pack('<Ii', 0x1000083E, -1).hex())
c(op='poke', addr='jthreadResetFunc', hex=struct.pack('<I', fn).hex())
st = c(op='state'); start = st['frame']; nxt = 0; last = None
while st['frame'] - start < 9000:
    if st['scene'] != last: print(st['frame'], st['scene'], st['map'], flush=True); last = st['scene']
    if st['scene'] in ('ev2110', 'ev2120', 'ev2121', 'ev2130') and st['frame'] >= nxt:
        c(op='shot', path='%s/%06d_%s.png' % (D, st['frame'], st['scene'])); nxt = st['frame'] + 300
    if st['scene'].startswith('cf') and st['frame'] - start > 600: break
    if any(x[2] in (8, 0x11) or x[3] == 1 for x in autoplay.windows(c)): st = c(op='press', buttons='CIRCLE', hold=1, gap=2)
    else: st = c(op='idle', n=6)
print('end', st)
