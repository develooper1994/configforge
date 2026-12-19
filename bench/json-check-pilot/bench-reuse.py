from pathlib import Path
from hashlib import sha256
from statistics import median
import argparse,json,random,subprocess

parser=argparse.ArgumentParser()
parser.add_argument('--seed',type=int,default=73121); parser.add_argument('--reps',type=int,default=21)
ns=parser.parse_args()
assert 21<=ns.reps<=201
root=Path.cwd(); src=root/'src'; d=root/'corpus';d.mkdir(exist_ok=True)
rng=random.Random(ns.seed)
def write(name,data):
    p=d/name;p.write_bytes(data);return p
def j(name,obj,ascii=False):
    return write(name,json.dumps(obj,ensure_ascii=ascii,separators=(',',':')).encode('utf-8'))
small=[j(f'small-{i}.json',{'k':i,'s':f'metin {i}','flag':bool(i&1),'items':[i,i+1]}) for i in range(700)]
body="merhaba öyku Ελληνικά кириллица 你好 / repeated semantics " * 20
long_plain=j('long-plain.json',{'messages':[body+str(i) for i in range(1500)]})
long_escaped=j('long-escaped.json',{'messages':[(body[:80]+'\n\r"\\\t\x00')*3+str(i) for i in range(650)]},True)
cbor=write('small.cbor',b'\xa1\x61x\x01')
toml=write('small.toml',b'x = "registered"\n')
yaml=write('small.yaml',b'x: "registered"\n')
ini=write('small.ini',b'[d]\nx=registered\n')
j5=write('small.json5',b'{x:"registered", /* reserved */ other:42}')
properties=write('small.properties',b'x=registered\n')
checked=[("real",['check',src/'CMakePresets.json']),
         ("held-out-real",['check',src/'tests/gen/golden_contract.json']),
         ("space-policy",['check',write('whitespace.json',b'{\r\n\t"x" : "yes"\r\n, "b" :true }')]),
         ("bom-policy",['check',write('bom.json',b'\xef\xbb\xbf{"x":"bom"}')]),
         ("duplicates-policy",['check',write('duplicates.json',b'{"x":"one","x":"two"}')]),
         ("long-key-policy",['check',j('long-key.json',{'k'*256:'value'})]),
         ("unicode-fallback",['check',write('unicode.json',b'{"text":"\\u0000\\u0041\\ud83d\\ude00"}')]),
         ("plain-values",['check',long_plain]),("escaped-values",['check',long_escaped]),
         ("fallback-formats",['check',toml,yaml,ini,j5,properties,cbor]),
         ("number",['check',write('number.json',b'{"ratio":-1.2345678901234567e-23,"i":123456789012345}')] ),
         ("bad-escape",['check',write('bad-escape.json',b'{"x":"bad\\z"}')]),
         ("bad-unicode",['check',write('bad-unicode.json',b'{"x":"\\ud800"}')]),
         ("bad-encoding-priority",['check',write('bad-encoding.json',b'{"bad":,"text":"\xff"}')]),
         ("bad-after-text",['check',write('bad-after.json',b'{"x":"text", "y":true}  x')]),
         ("truncated",['check',write('truncated.json',b'{"x":"open')]),
         ("empty",['check',write('empty.json',b'')]),
         ("not-object",['check',write('array.json',b'["valid-but-not-config"]')]),
         ("conversion-unchanged",['convert',write('converted.json',b'{"x":"text","b":"a\\u00e9","yes":true}'),'--to','json','--compact']),
         ("mixed-results",['check',small[0],d/'bad-escape.json',d/'missing.json',small[1]]),
         ("format-override",['check',small[0],'--as','json']),
         ("stdin",['check','--as','json','-'])]
def invoke(name,args, tag):
    p=subprocess.run([root/name,*args],input=b'{"s":"stdin"}' if tag=='stdin' else None,
                     capture_output=True,timeout=25,check=False)
    return [p.returncode,sha256(p.stdout).hexdigest(),sha256(p.stderr).hexdigest()]
checks={}
for key,args in checked:
    a,b=[invoke(n,args,key) for n in ('candidate','reused')]
    assert a==b,(key,a,b)
    checks[key]=a
assert checks['bad-escape'][0]==1 and checks['plain-values'][0]==0 and checks['conversion-unchanged'][0]==0
print(json.dumps({'checks':checks,'seed':ns.seed,'samples':ns.reps}),flush=True)
cases={
    'tiny-700':small, 'real-json-batch':[src/'CMakePresets.json',src/'tests/gen/golden_contract.json']*48,
    'long-plain':[long_plain], 'long-escaped':[long_escaped], 'non-json-control':[toml,yaml,ini,j5,properties,cbor]*48,
}
for label,paths in cases.items():
    if label not in ("tiny-700","real-json-batch","non-json-control"): continue
    stats={n:[] for n in ('candidate','reused')}
    for k in range(ns.reps):
        order=list(stats);rng.shuffle(order)
        for n in order:
            p=subprocess.run([root/'measure',root/n,'check',*paths],capture_output=True,text=True,check=True,timeout=25)
            wall,user,sys,maxrss=map(float,p.stdout.split());stats[n].append([wall,user+sys,maxrss])
    print(json.dumps(dict(label=label,files=len(paths),bytes=sum(p.stat().st_size for p in paths),
          columns=['wall_ms','total_cpu_ms','peak_rss_KiB'],median={n:[round(median(z),3) for z in zip(*stats[n])] for n in stats},samples=stats)),flush=True)
