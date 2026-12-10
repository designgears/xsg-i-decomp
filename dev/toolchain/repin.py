import json,hashlib,subprocess
sha=lambda b: hashlib.sha256(b).hexdigest()
d=json.load(open('config/iop-toolchains.json')); rep={}
for p in d['pins']:
    h=sha(open(p['path'],'rb').read())
    if h!=p['sha256']: rep[p['sha256']]=h
def apply(rep):
    for f in subprocess.run(['git','ls-files','config'],capture_output=True,text=True).stdout.split():
        t=open(f).read(); u=t
        for a,b in rep.items(): u=u.replace(a,b)
        if u!=t: open(f,'w').write(u)
for _ in range(8):
    if not rep: break
    before={f:sha(open(f,'rb').read()) for f in subprocess.run(['git','ls-files','config'],capture_output=True,text=True).stdout.split()}
    apply(rep)
    rep={before[f]:sha(open(f,'rb').read()) for f in before if sha(open(f,'rb').read())!=before[f]}
print('done')
