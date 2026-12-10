"""List each set's programs: entry (iaddiu vi14,0xa ; jalr) -> stop subroutine -> loop (return address)."""
import sys, re
sys.path.insert(0, 'port/tools')
import vu_disasm as vd
sets = vd.blob_sets(vd.BLOB)
for si, (off, micro, size, ups) in enumerate(sets):
    progs = []
    pc = 0
    while pc < size:
        u, fl, l, k, t, hi = vd.decode(micro, pc)
        m = re.match(r'iaddiu vi14, vi0, (0x[0-9a-f]+)', l or '')
        if m:
            # find the jalr within the next 3 pairs
            for d in (8, 16, 24):
                _, _, l2, _, _, _ = vd.decode(micro, pc + d)
                if l2 and l2.startswith('jalr vi15, vi14'):
                    progs.append((pc, int(m.group(1), 16) * 8, pc + d + 16))
                    break
        pc += 8
    # a program: consecutive pairs  (0x50 init call) then (stop call) -> loop = return addr of the stop call
    out = []
    for i, (pc, tgt, ret) in enumerate(progs):
        if tgt != 0x50 and i > 0 and progs[i-1][1] == 0x50 and progs[i-1][2] == pc:
            out.append(f"entry 0x{progs[i-1][0]:04x} stop 0x{tgt:04x} loop 0x{ret:04x}")
        elif tgt != 0x50 and not (i > 0 and progs[i-1][1] == 0x50 and progs[i-1][2] == pc):
            out.append(f"   call 0x{tgt:04x} at 0x{pc:04x} -> 0x{ret:04x}")
    print(f"set {si} size 0x{size:x}")
    for o in out:
        if not o.startswith('   '): print('  ', o)
