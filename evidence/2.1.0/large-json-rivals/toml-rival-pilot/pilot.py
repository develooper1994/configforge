"""Scope check before timing: no ranking if accepted values differ."""
import hashlib,json,random,subprocess
variants=('cf','tomlpp','toru')
r=random.Random(868088)
for name,n in (('common',36),('width-40',40)):
    raw=('label = "Türkçe\\nUTF-8"\nflag = false\nint = -9223372036854775808\n'
         'x = 0b1'+''.join(r.choices('01',k=n-1))+'\nhex = 0x7fff_ffff_ffff_ffff\n').encode()
    res=[subprocess.run(['./'+v],input=raw,capture_output=True) for v in variants]
    assert res[1].stdout==res[2].stdout and all(x.returncode==0 for x in res[1:])
    if name=='common': assert res[0].stdout==res[1].stdout and res[0].returncode==0
    else: assert res[0].returncode==3 and b'malformed integer' in res[0].stderr, res[0]
    print(json.dumps(dict(case=name,input=raw.decode(),sha256=hashlib.sha256(raw).hexdigest(),
               status={v:x.returncode for v,x in zip(variants,res)},expected=res[1].stdout.decode(),cf_error=res[0].stderr.decode())))
