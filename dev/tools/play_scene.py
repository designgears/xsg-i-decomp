"""play_scene.py SCENE SHOTDIR [MAXFRAMES] [EVERY]: from a loaded field save, jump to SCENE (ev/cf name) and play
it (text answered, nothing skipped) until MAXFRAMES or a field scene after it; a shot every EVERY frames.
Logs 'frame scene map' on every scene change.  Run from port/tools/agent."""
import os, sys, struct
sys.path.insert(0, '.')
import autoplay
S, D = sys.argv[1], sys.argv[2]
N = int(sys.argv[3]) if len(sys.argv) > 3 else 6000
E = int(sys.argv[4]) if len(sys.argv) > 4 else 60
os.makedirs(D, exist_ok=True)
dest = int(S[2:]) | (0x10000000 if S.startswith('ev') else 0)
c = autoplay.Ctl()
fn = c(op='sym', name='scriptReset_jump')['addr']
c(op='poke', addr='args_jump', hex=struct.pack('<Ii', dest, -1).hex())
c(op='poke', addr='jthreadResetFunc', hex=struct.pack('<I', fn).hex())
st = c(op='state'); start = st['frame']; nxt = 0; last = None; seen = False; after = None
while st['frame'] - start < N:
    if st['scene'] != last:
        print(st['frame'], st['scene'], st['map'], flush=True); last = st['scene']
        if st['scene'] == S: seen = True
    if seen and st['frame'] >= nxt:
        c(op='shot', path='%s/%06d_%s.png' % (D, st['frame'], st['scene'])); nxt = st['frame'] + E
    if seen and after is None and st['scene'] != S and st['scene'].startswith('cf'): after = st['frame']
    if after is not None and st['frame'] - after > 600: break
    if any(x[2] in (8, 0x11) or x[3] == 1 for x in autoplay.windows(c)): st = c(op='press', buttons='CIRCLE', hold=1, gap=2)
    else: st = c(op='idle', n=6)
print('end', st)
