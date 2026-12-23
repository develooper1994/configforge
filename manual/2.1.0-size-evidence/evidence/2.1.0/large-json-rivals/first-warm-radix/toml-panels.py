from pathlib import Path
s=Path('warm-panels.py').read_text()
s=s.replace("variants=('both','early9','early19','yy')","variants=('original','shift','radix')")
a=s.index("print(json.dumps(dict(stage='freeze'")
b=s.index('        raw=',a)
s=s[:a]+'''print(json.dumps(dict(stage='freeze',seed=master,cpu=cpu,binaries={
 v:sha((p/(v+'-toml')).read_bytes()) for v in variants
})),flush=True)
for case,n,radix,k in [('binary',10000,2,'b'),('octal',15000,8,'o'),('hex',19000,16,'x')]:
    for i in range(9):
        seed=R.getrandbits(64);r=random.Random(seed)
        values=[r.randrange(0,2**r.randint(3,39 if radix==2 else 63)) for j in range(n)]
        spell=['0'+k+format(v,k) for v in values]
        for j in range(0,n,4):
            a=spell[j][2:]
            if len(a)>3:
                cut=len(a)//2
                spell[j]=spell[j][:2]+a[:cut]+'_'+a[cut:]
'''+s[b:]
a=s.index('        raw=')
b=s.index("        f=Path",a)
s=s[:a]+'''        raw=('quotes=['+','.join(spell)+']\\n').encode()
'''+s[b:]
a=s.index('        bits=')
b=s.index('        sign=',a)
s=s[:a]+"        bits=[struct.pack('>q',v).hex() for v in values]\n"+s[b:]
s=s.replace("v+'-'+k","v+'-toml'")
s=s.replace(",f,'14'",",f,'8'")
Path('toml-panels-generated.py').write_text(s)
