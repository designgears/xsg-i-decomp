import json,socket,struct,sys
def ctl(cmds):
    s=socket.socket(socket.AF_UNIX); s.connect('/tmp/xsg-agentd.sock'); f=s.makefile('rwb',buffering=0); out=[]
    for c in cmds:
        f.write((json.dumps(c)+'\n').encode()); out.append(json.loads(f.readline()))
    return out
def tw():
    r=ctl([{'op':'peek','addr':'tcomponent','off':i*0x5b0,'n':0x40} for i in range(4)]+[{'op':'peek','addr':'groupStatus','n':8}])
    rows=[]
    for i in range(4):
        b=bytes.fromhex(r[i]['hex'])
        flags,st,kg=struct.unpack_from('<IHH',b,0x10)
        rows.append((i,hex(flags),hex(st),hex(kg),hex(struct.unpack_from('<H',b,0x32)[0])))
    return rows, r[4]['hex']
if __name__=='__main__':
    print(tw())
