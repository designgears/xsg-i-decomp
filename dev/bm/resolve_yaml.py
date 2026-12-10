import re,sys
# resolve conflict hunks in splat yaml: per subsegment name, C ownership (.bss/.sbss) from either side wins
for p in sys.argv[1:]:
    s=open(p).read()
    def fix(m):
        a,b=m.group(1).splitlines(True),m.group(2).splitlines(True)
        if len(a)!=len(b): raise SystemExit(f'{p}: hunk shapes differ')
        out=[]
        for x,y in zip(a,b):
            nx=re.search(r'name: (\S+) \}',x); ny=re.search(r'name: (\S+) \}',y)
            assert nx and ny and nx.group(1)==ny.group(1), (x,y)
            out.append(x if '{ type: .' in x else y)
        return ''.join(out)
    s=re.sub(r'<<<<<<< [^\n]*\n(.*?)=======\n(.*?)>>>>>>> [^\n]*\n',fix,s,flags=re.S)
    open(p,'w').write(s)
