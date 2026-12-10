import sys, struct
sys.path.insert(0, '.')
from autoplay import Ctl
c = Ctl()
base = c(op='sym', name='MapUnit')['addr']
for i in range(64):
    u = bytes.fromhex(c(op='peek', addr=base + i*0x300, n=0x300)['hex'])
    fl, fn = struct.unpack_from('<II', u, 0)
    ident = struct.unpack_from('<h', u, 0xa4)[0]
    if fl == 0 and ident in (0, -1): continue
    p = u[0x1a0:]
    kind = struct.unpack_from('<h', p, 2)[0]
    ev, link, axis, dt = struct.unpack_from('<bbbb', p, 4)
    lim = struct.unpack_from('<h', p, 8)[0]
    ps = struct.unpack_from('<6f', p, 0xc); trig, trav = struct.unpack_from('<2f', p, 0x24)
    print(f'u{i} id{ident} fl={fl:08x} fn={fn:08x} phase={u[0xa2]} timer={struct.unpack_from("<H",u,0xa8)[0]} kind={kind} ev={ev} link={link} axis={axis} dtype={dt} lim={lim} trig={trig:.3f} trav={trav:.3f}')
    print('   model', struct.unpack_from('<4f', u, 0x10), 'rest', struct.unpack_from('<4f', u, 0xb0), 'pos', struct.unpack_from('<4f', u, 0xc0), 'parts', ['%.3f'%v for v in ps])
print(c(op='state'))
