"""ladder_scan.py SCENES...: jump to each cf scene, list floor triangles with a ladder attribute."""
import sys, struct
sys.path.insert(0, '.')
import autoplay, nav
c = autoplay.Ctl()
fn = c(op='sym', name='scriptReset_jump')['addr']
for sc in sys.argv[1:]:
    n = int(sc[2:])
    c(op='poke', addr='args_jump', hex=struct.pack('<Ii', n, -1).hex())
    c(op='poke', addr='jthreadResetFunc', hex=struct.pack('<I', fn).hex())
    st = c(op='state'); f0 = st['frame']
    while st['frame'] - f0 < 1500 and not (st['scene'] == sc and st['mode'] == 2 and st['frame'] - f0 > 200):
        if any(x[2] in (8, 0x11) or x[3] == 1 for x in autoplay.windows(c)): st = c(op='press', buttons='CIRCLE', hold=1, gap=2)
        else: st = c(op='idle', n=20)
    m = nav.floor_mesh(c)
    lad = [(i, t) for i, t in enumerate(m) if any(0x100000 <= (w & 0xFFFF0000) <= 0x1F0000 for w in (t[3] & 0xFFFFFFFF, t[3] >> 32))]
    print(sc, st['scene'], st['map'], 'tris', len(m), 'ladder', len(lad), flush=True)
    for i, t in lad[:6]: print('   ', i, hex(t[3]), [tuple(round(v, 3) for v in p) for p in t[:3]], flush=True)
